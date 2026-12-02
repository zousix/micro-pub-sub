#define _POSIX_C_SOURCE 200809L

#include "mps_linux_app.h"

#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static mps_linux_context_t context; //三个线程共用的消息池、队列和链路对象

//所有工作线程退出后，回收普通队列仍持有的消息引用。
static void drain_queue(mps_linux_queue_t *queue)
{
  mps_message_handle_t handle; //本次从遗留队列取得的引用

  while (mps_linux_queue_try_pop(queue, &handle) == 0)
  {
    (void)mps_linux_message_pool_release(&context.message_pool, handle);
  }
}

//所有工作线程退出后，按优先级回收发送队列仍持有的消息引用。
static void drain_qos_queue(mps_linux_qos_queue_t *queue)
{
  mps_message_handle_t handle; //本次从遗留QoS队列取得的引用

  while (mps_linux_qos_queue_try_pop(queue, &handle) == 0)
  {
    (void)mps_linux_message_pool_release(&context.message_pool, handle);
  }
}

//启动顺序：初始化共享资源 → 后续打开链路、创建线程 → 退出后逆序清理。
int main(int argc, char *argv[])
{
  int exit_code = 1; //默认失败，全部初始化成功后改为0
  pthread_t router_thread; //保存Router线程标识，后续用于等待线程退出
  pthread_t spi_thread; //保存SPI线程标识
  pthread_t application_thread; //保存Application线程标识
  int result; //pthread函数直接返回的错误码
  sigset_t signals; //保存main要等待的SIGINT和SIGTERM
  int received_signal; //保存sigtimedwait收到的信号编号或失败返回值
  bool router_started = false; //只join已经创建成功的线程
  bool spi_started = false;
  bool application_started = false;
  bool cancel_waiting = false; //OTA退出信号先交给Application取消，第二次信号强制退出。
  struct timespec cancel_start = {0};
  int cancel_exit_code = 130;

  //先取得并校验启动参数；此时还没有打开链路或创建线程。
  if (argc != 1)
  {
    if (argc != 5 || strcmp(argv[1], "--ota") != 0)
    {
      fprintf(stderr, "用法：%s --ota 固件.bin 版本号 升级编号\n", argv[0]);
      return 1;
    }

    char *end;
    errno = 0;
    unsigned long long version = strtoull(argv[3], &end, 10);
    if (errno != 0 || argv[3][0] < '0' || argv[3][0] > '9' ||
        *end != '\0' || version == 0 || version > UINT32_MAX)
    {
      fprintf(stderr, "版本号必须是非0的32位十进制整数\n");
      return 1;
    }

    errno = 0;
    unsigned long long session_id = strtoull(argv[4], &end, 10);
    if (errno != 0 || argv[4][0] < '0' || argv[4][0] > '9' ||
        *end != '\0' || session_id == 0 || session_id > UINT32_MAX)
    {
      fprintf(stderr, "升级编号必须是非0的32位十进制整数\n");
      return 1;
    }

    context.ota_file_path = argv[2];
    context.ota_image_version = (uint32_t)version;
    context.ota_session_id = (uint32_t)session_id;
  }

  //先准备main负责处理的两种退出信号，下一步再应用线程屏蔽规则。
  sigemptyset(&signals);
  sigaddset(&signals, SIGINT);
  sigaddset(&signals, SIGTERM);

  result = pthread_sigmask(SIG_BLOCK, &signals, NULL);
  if (result != 0)
  {
    errno = result;
    perror("pthread_sigmask");
    return 1;
  }

  if (mps_linux_context_init_resources(&context) < 0)
  {
    perror("Shared resources init");
    return exit_code;
  }

  //共享资源均已就绪，打开SPI和GPIO并绑定Transport。
  if (mps_linux_context_open_link(&context) < 0)
  {
    perror("Link open");
    goto destroy_spi_tx_queue;
  }

  //资源已就绪，Router入口接收同一个上下文地址。
  result = pthread_create(&router_thread, NULL, mps_linux_router_thread_main, &context);
  if (result != 0)
  {
    errno = result;
    perror("Router thread create");
    goto close_link;
  }
  router_started = true;

  //Router已等待两方向消息，接着启动独占SPI、GPIO和Transport的线程。
  result = pthread_create(&spi_thread, NULL, mps_linux_spi_thread_main, &context);
  if (result != 0)
  {
    errno = result;
    perror("SPI thread create");
    goto stop_threads;
  }
  spi_started = true;

  //两个消费者均已启动，最后启动Application执行OTA或发布control/led。
  result = pthread_create(&application_thread, NULL, mps_linux_application_thread_main, &context);
  if (result != 0)
  {
    errno = result;
    perror("Application thread create");
    goto stop_threads;
  }
  application_started = true;

  printf("Micro-PubSub运行中，按Ctrl+C退出。\n");

  //每轮最多等待100ms；同时检查工作线程是否提前退出。
  while (!atomic_load(&context.worker_failed))
  {
    if (context.ota_file_path != NULL && atomic_load(&context.ota_done))
    {
      bool success = atomic_load(&context.ota_success);
      bool canceling = atomic_load(&context.ota_cancel_sent);
      if ((!success && !canceling) || atomic_load(&context.ota_ack_sent))
      {
        exit_code = success ? 0 : (atomic_load(&context.ota_cancel_requested) ? cancel_exit_code : 1);
        break;
      }
    }
    if (cancel_waiting)
    {
      struct timespec now;
      if (clock_gettime(CLOCK_MONOTONIC, &now) < 0 || now.tv_sec - cancel_start.tv_sec >= 12)
      {
        fprintf(stderr, "OTA退出等待超时，关闭本地链路；远端状态需重新确认\n");
        break;
      }
    }

    struct timespec timeout = {0, 100000000}; //100ms

    received_signal = sigtimedwait(&signals, NULL, &timeout);

    if (received_signal == SIGINT || received_signal == SIGTERM)
    {
      if (context.ota_file_path != NULL && !cancel_waiting)
      {
        cancel_waiting = true;
        cancel_exit_code = received_signal == SIGINT ? 130 : 143;
        if (clock_gettime(CLOCK_MONOTONIC, &cancel_start) < 0) break;
        atomic_store(&context.ota_cancel_requested, true);
        fprintf(stderr, "正在结束OTA；接收阶段先取消，结束校验阶段等待最终结果。再次按Ctrl+C强制退出。\n");
        continue;
      }
      exit_code = atomic_load(&context.worker_failed) ? 1 : 0;
      if (context.ota_file_path != NULL) exit_code = cancel_exit_code;
      break;
    }

    if (received_signal < 0 && (errno == EAGAIN || errno == EINTR))
    {
      continue;
    }

    perror("sigtimedwait");
    break;
  }

  if (atomic_load(&context.worker_failed))
  {
    fprintf(stderr, "工作线程提前退出，停止程序并清理资源\n");
  }

stop_threads:
  //通知循环退出，并唤醒可能阻塞在空队列上的线程。
  atomic_store(&context.stopping, true);
  mps_linux_queue_stop(&context.publish_queue);
  mps_linux_queue_stop(&context.router_rx_queue);
  mps_linux_queue_stop(&context.application_queue);
  mps_linux_qos_queue_stop(&context.spi_tx_queue);

  if (application_started)
  {
    result = pthread_join(application_thread, NULL);
    if (result != 0)
    {
      errno = result;
      perror("Application thread join");
      return 1;
    }
  }

  if (router_started)
  {
    result = pthread_join(router_thread, NULL);
    if (result != 0)
    {
      errno = result;
      perror("Router thread join");
      return 1;
    }
  }

  if (spi_started)
  {
    result = pthread_join(spi_thread, NULL);
    if (result != 0)
    {
      errno = result;
      perror("SPI thread join");
      return 1;
    }
  }

  //三个线程均已退出，现在可以安全取出并释放队列里的遗留引用。
  drain_queue(&context.publish_queue);
  drain_queue(&context.router_rx_queue);
  drain_queue(&context.application_queue);
  drain_qos_queue(&context.spi_tx_queue);

close_link:
  //线程未创建或已经全部join，可以安全读取最终Transport状态。
  if (context.transport.pending_tx_seq != 0)
  {
    fprintf(stderr,
            "退出时Reliable序号%u仍未确认，执行结果不确定\n",
            (unsigned int)context.transport.pending_tx_seq);
  }

  //主动撤销事务认领，避免进程退出后STM32仍看到CLAIM高电平。
  if (mps_linux_gpio_write_claim(&context.gpio, false) < 0)
  {
    perror("Release CLAIM");
    exit_code = 1;
  }

  mps_linux_gpio_close(&context.gpio);
  mps_linux_spi_close(&context.spi);

destroy_spi_tx_queue:
  mps_linux_qos_queue_destroy(&context.spi_tx_queue);

  mps_linux_queue_destroy(&context.application_queue);
  mps_linux_queue_destroy(&context.router_rx_queue);
  mps_linux_queue_destroy(&context.publish_queue);
  mps_linux_message_pool_destroy(&context.message_pool);
  return exit_code;
}
