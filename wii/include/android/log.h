// Android's log calls, sent to the console and debug.log.
#ifndef WII_ANDROID_LOG_H
#define WII_ANDROID_LOG_H
#define ANDROID_LOG_INFO 4
#define ANDROID_LOG_WARN 5
#define ANDROID_LOG_ERROR 6
int __android_log_print(int level, const char* tag, const char* format, ...);
#endif
