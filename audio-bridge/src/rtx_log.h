// SPDX-License-Identifier: Apache-2.0
#pragma once
#ifndef RTX_LOG_H
#define RTX_LOG_H
extern "C" int __android_log_print(int prio, const char* tag, const char* fmt, ...)
        __attribute__((format(printf, 3, 4)));
#define RTX_LOG_PRIO_INFO 4
#define RTX_LOG_PRIO_WARN 5
#define RTX_LOG_PRIO_ERROR 6
#define ALOGI(...) __android_log_print(RTX_LOG_PRIO_INFO, LOG_TAG, __VA_ARGS__)
#define ALOGW(...) __android_log_print(RTX_LOG_PRIO_WARN, LOG_TAG, __VA_ARGS__)
#define ALOGE(...) __android_log_print(RTX_LOG_PRIO_ERROR, LOG_TAG, __VA_ARGS__)
#endif
