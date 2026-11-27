#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#  include <windows.h>
#else
#  include <sys/time.h>
#  include <unistd.h>
#endif

#include "utils_time.h"


bool is_leap_year(int year)
{
    if ((year % 4 == 0 && year % 100) || year % 400 == 0)
        return true;

    return false;
}


int days_of_month(int year, int month)
{
    static const uint8_t _MONTH_DAYS[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};

    if (month < 1 || month > 12)
        return 0;

    if (month == 2 && is_leap_year(year))
        return 29;

    return _MONTH_DAYS[month - 1];
}


int weekday_by_kimlarsen(int year, int month, int day)
{
    if (month < 3) {
        month += 12;
        year--;
    }

    int k = year % 100;
    int j = year / 100;

    int w = (day + (13 * (month + 1)) / 5 + k + k / 4 + j / 4 - 2 * j) % 7;

    return (w + 6) % 7;
}


int day_of_year(int year, int month, int day)
{
    if (month < 1 || month > 12 || day < 1 || day > days_of_month(year, month))
        return 0;

    int cnt = day;
    for (int i = 1; i < month; i++)
        cnt += days_of_month(year, i);

    return cnt;
}


int days_between(time_t t1, time_t t2)
{
    double diff = difftime(t2, t1);

    return (int)(diff / 86400.0);
}


bool is_time_valid(struct tm* target)
{
    if (target == NULL)
        return false;

    if (target->tm_year < 70 || target->tm_year > 200) /* 1970-2100 */
        return false;
    if ((target->tm_mon < 0) || (target->tm_mon > 11))
        return false;
    if ((target->tm_mday < 1) || (target->tm_mday > 31))
        return false;
    if ((target->tm_hour < 0) || (target->tm_hour > 23))
        return false;
    if ((target->tm_min < 0) || (target->tm_min > 59))
        return false;
    if ((target->tm_sec < 0) || (target->tm_sec > 60)) /* 60 留给闰秒 */
        return false;

    const int year  = target->tm_year + 1900;
    const int month = target->tm_mon + 1;
    const int day   = target->tm_mday;

    if (day > days_of_month(year, month))
        return false;

    /* tm_wday 有效范围是 0-6, 超出视为"未指定"(UTIL_TM_WDAY_UNSET)并跳过星期校验。
     * 只解析出年月日时分秒的调用方属于这种情况, 不能拿它去比对星期。
     * struct tm 的 tm_wday 与 weekday_by_kimlarsen() 约定一致(0 = 周日), 直接比较。 */
    if (target->tm_wday >= 0 && target->tm_wday <= 6) {
        if (target->tm_wday != weekday_by_kimlarsen(year, month, day))
            return false;
    }

    return true;
}


time_t timestr_to_second(const char* str, const char* format)
{
    if (str == NULL)
        return 0;

    const char* pattern = NULL;
    if (format == NULL) {
        printf("timestr_to_second: format is NULL\n");
        return 0;
    }

    if (strcmp(format, "yyyy-MM-dd HH:mm:ss") == 0) {
        pattern = "%04d-%02d-%02d %02d:%02d:%02d";
    }
    else if (strcmp(format, "yyyy-MM-ddTHH:mm:ssZ") == 0) {
        pattern = "%04d-%02d-%02dT%02d:%02d:%02dZ";
    }
    else if (strcmp(format, "yyyyMMddHHmmss") == 0) {
        pattern = "%04d%02d%02d%02d%02d%02d";
    }
    else {
        printf("unsupported time format[%s]!\n", format);
        return 0;
    }

    struct tm dt;
    memset(&dt, 0, sizeof(dt));

    if (6 != sscanf(str, pattern, &dt.tm_year, &dt.tm_mon, &dt.tm_mday, &dt.tm_hour, &dt.tm_min, &dt.tm_sec)) {
        printf("timestr[%s] sscanf failed!\n", str);
        return 0;
    }

    dt.tm_year -= 1900;
    dt.tm_mon -= 1;
    dt.tm_isdst = 0; /* 不考虑夏令时, 若此项不设置, 在linux下mktime()可能返回-1 */

    /* sscanf 只填了年月日时分秒, 星期与年内天数未指定。
     * 不置成"未指定"的话, is_time_valid() 会拿栈上残留值去比对星期。 */
    dt.tm_wday = UTIL_TM_WDAY_UNSET;
    dt.tm_yday = 0;

    if (!is_time_valid(&dt)) {
        printf("time string[%s] is invalid!\n", str);
        return 0;
    }

    return mktime(&dt);
}


int util_localtime(time_t* psec, struct tm* ptm)
{
    if (psec == NULL || ptm == NULL)
        return -1;

#ifdef _WIN32
    localtime_s(ptm, psec);
#else
    localtime_r(psec, ptm);
#endif

    return 0;
}


int util_timestr(char* dst, time_t sec, const char* format)
{
    if (dst == NULL || format == NULL) {
        printf("dst or format is NULL!\n");
        return -1;
    }

    const char* pattern = NULL;
    if (0 == strcmp(format, "yyyy-MM-dd HH:mm:ss")) {
        pattern = "%04d-%02d-%02d %02d:%02d:%02d";
    }
    else if (0 == strcmp(format, "yyyy-MM-ddTHH:mm:ssZ")) {
        pattern = "%04d-%02d-%02dT%02d:%02d:%02dZ";
    }
    else if (0 == strcmp(format, "yyyyMMddHHmmss")) {
        pattern = "%04d%02d%02d%02d%02d%02d";
    }
    else {
        printf("unsupported time format[%s]!\n", format);
        return -2;
    }

    dst[0] = '\0';

    struct tm dt;
    util_localtime(&sec, &dt);

    if ((int)strlen(format) !=
        sprintf(dst, pattern, dt.tm_year + 1900, dt.tm_mon + 1, dt.tm_mday, dt.tm_hour, dt.tm_min, dt.tm_sec))
    {
        printf("sprintf failed!\n");
        return -3;
    }

    return 0;
}


void delay_ms(int ms)
{
#ifdef _WIN32
    Sleep(ms);
#else
    usleep(ms * 1000);
#endif

    return;
}


uint64_t time_ms(void)
{
    uint64_t now_ms = 0;

#ifdef _WIN32
    static const uint64_t _DIFF_TO_UNIXTIME = 11644473600000LL;

    FILETIME ft;
    uint64_t now;

    GetSystemTimeAsFileTime(&ft);
    now    = (uint64_t)ft.dwLowDateTime + ((uint64_t)(ft.dwHighDateTime) << 32LL);
    now_ms = (now / 10000LL) - _DIFF_TO_UNIXTIME; /* now的单位为100ns */
#else
    struct timeval now;
    gettimeofday(&now, NULL);
    now_ms = ((uint64_t)now.tv_sec * 1000LL) + (now.tv_usec / 1000);
#endif

    return now_ms;
}


uint64_t cpu_ms(void)
{
    uint64_t now_ms = 0;

#ifdef _WIN32
    LARGE_INTEGER frequency; /* 计时器频率 */
    LARGE_INTEGER now;       /* 当前时间 */

    if (QueryPerformanceFrequency(&frequency)) { /* 获取计时器的频率(每秒的计数) */
        if (QueryPerformanceCounter(&now)) {     /* 获取当前计数 */
            now_ms = (now.QuadPart * 1000) / frequency.QuadPart;
        }
    }

#else
    struct timespec tp;
    clock_gettime(CLOCK_MONOTONIC, &tp);
    now_ms = ((uint64_t)tp.tv_sec) * 1000LL + (tp.tv_nsec / 1000000);
#endif

    return now_ms;
}


/* ------------------------------------------------------------------ */
/* ---------------------- 以上为时间相关工具函数 ---------------------- */
/* ------------------------------------------------------------------ */
/* ----------------------- 以下为定时器相关代码 ----------------------- */
/* ------------------------------------------------------------------ */


#define TMR_FLAG_SEC  (1 << 0)
#define TMR_FLAG_MIN  (1 << 1)
#define TMR_FLAG_HOUR (1 << 2)
#define TMR_FLAG_DAY  (1 << 3)
#define TMR_FLAG_WEEK (1 << 4)
#define TMR_FLAG_MON  (1 << 5)
#define TMR_FLAG_YEAR (1 << 6)


struct UserDefinedPeriod {
    uint64_t period; /* ms */
    uint64_t last_ms;

    struct UserDefinedPeriod* next;
};

struct UtilTimerImpl {
    uint8_t   flag;
    uint64_t  now_ms;
    struct tm last_tm;
    struct tm curr_tm;

    struct UserDefinedPeriod* user_define;
};


UtilTimer timer_new(bool set_all_flag)
{
    UtilTimer tmr = (UtilTimer)malloc(sizeof(struct UtilTimerImpl));
    if (tmr == NULL) {
        printf("timer_new() failed\n");
        return NULL;
    }

    if (set_all_flag)
        memset(&tmr->last_tm, 0xff, sizeof(struct tm)); /* 首次所有标识将置1 */
    else {
        time_t now_sec = time(NULL);
        LOCAL_TIME(&now_sec, &tmr->last_tm);
    }

    tmr->user_define = NULL;

    return tmr;
}


void timer_del(UtilTimer self)
{
    if (self == NULL)
        return;

    /* free user defined period list */
    struct UserDefinedPeriod* p = self->user_define;
    while (p != NULL) {
        struct UserDefinedPeriod* next = p->next;
        free(p);
        p = next;
    }

    free(self);
}


/**
 * @brief   用户自定义的定时器周期处理, 在 timer_refresh() 中清除 flag 之前调用
 */
static void _user_defined_running(UtilTimer self)
{
    struct UserDefinedPeriod* p = self->user_define;
    while (p != NULL) {
        if (self->now_ms - p->last_ms >= p->period)
            p->last_ms = self->now_ms;

        p = p->next;
    }
}


/**
 * @brief   call this function in the start of loop
 */
void timer_refresh(UtilTimer self)
{
    /* 先处理自定义周期 */
    _user_defined_running(self);

    self->flag = 0; /* clear timer flag */

    time_t now_sec = time(NULL);
    LOCAL_TIME(&now_sec, &self->curr_tm);

    self->now_ms = time_ms();

    if (self->curr_tm.tm_sec != self->last_tm.tm_sec) {
        self->last_tm.tm_sec = self->curr_tm.tm_sec;
        self->flag |= TMR_FLAG_SEC;
    }
    if (self->curr_tm.tm_min != self->last_tm.tm_min) {
        self->last_tm.tm_min = self->curr_tm.tm_min;
        self->flag |= TMR_FLAG_MIN;
    }
    if (self->curr_tm.tm_hour != self->last_tm.tm_hour) {
        self->last_tm.tm_hour = self->curr_tm.tm_hour;
        self->flag |= TMR_FLAG_HOUR;
    }
    if (self->curr_tm.tm_mday != self->last_tm.tm_mday) {
        self->last_tm.tm_mday = self->curr_tm.tm_mday;
        self->flag |= TMR_FLAG_DAY;
    }
    if (self->curr_tm.tm_wday != self->last_tm.tm_wday) {
        self->last_tm.tm_wday = self->curr_tm.tm_wday;
        self->flag |= TMR_FLAG_WEEK;
    }
    if (self->curr_tm.tm_mon != self->last_tm.tm_mon) {
        self->last_tm.tm_mon = self->curr_tm.tm_mon;
        self->flag |= TMR_FLAG_MON;
    }
    if (self->curr_tm.tm_year != self->last_tm.tm_year) {
        self->last_tm.tm_year = self->curr_tm.tm_year;
        self->flag |= TMR_FLAG_YEAR;
    }

    return;
}


static struct UserDefinedPeriod* _user_last_node(UtilTimer self)
{
    struct UserDefinedPeriod* p = self->user_define;
    while (p != NULL) {
        if (p->next == NULL)
            return p;
        p = p->next;
    }

    return NULL;
}


/**
 * @brief   添加一个用户自定义的定时器周期, 并返回新节点指针
 */
static struct UserDefinedPeriod* _user_add_node(UtilTimer self, uint64_t ms)
{
    struct UserDefinedPeriod* new_node = (struct UserDefinedPeriod*)malloc(sizeof(struct UserDefinedPeriod));
    if (new_node == NULL)
        return NULL;

    new_node->period  = ms;
    new_node->last_ms = self->now_ms;
    new_node->next    = NULL;

    struct UserDefinedPeriod* last_node = _user_last_node(self);
    if (last_node == NULL)
        self->user_define = new_node;
    else
        last_node->next = new_node;

    return new_node;
}


/**
 * @brief   查找用户自定义的定时器周期, 若不存在则添加并返回新节点指针
 */
struct UserDefinedPeriod* _user_find_node(UtilTimer self, uint64_t ms)
{
    struct UserDefinedPeriod* p = self->user_define;
    while (p != NULL) {
        if (p->period == ms)
            return p;
        p = p->next;
    }

    return _user_add_node(self, ms);
}


bool past_interval(UtilTimer self, uint64_t ms)
{
    if (self == NULL || ms == 0)
        return false;

    struct UserDefinedPeriod* user_node = _user_find_node(self, ms);
    if (user_node == NULL)
        return false;

    if (self->now_ms - user_node->last_ms < ms)
        return false;

    return true;
}


bool past_second(UtilTimer self)
{
    return self->flag & TMR_FLAG_SEC;
}


bool past_minute(UtilTimer self)
{
    return self->flag & TMR_FLAG_MIN;
}


bool past_hour(UtilTimer self)
{
    return self->flag & TMR_FLAG_HOUR;
}


bool past_day(UtilTimer self)
{
    return self->flag & TMR_FLAG_DAY;
}


bool past_week(UtilTimer self)
{
    return self->flag & TMR_FLAG_WEEK;
}


bool past_month(UtilTimer self)
{
    return self->flag & TMR_FLAG_MON;
}


bool past_quarter(UtilTimer self)
{
    if (self == NULL)
        return false;

    /* 季度起始月为 1/4/7/10, 等价于 (month - 1) % 3 == 0。
     * 这里显式写成取模而非 (month + 2) % 3, 让"季度起始"这层含义直接可读 */
    return (past_month(self) && ((now_month(self) - 1) % 3 == 0));
}


bool past_year(UtilTimer self)
{
    return self->flag & TMR_FLAG_YEAR;
}


/**
 * @brief   获取当前时间戳
 */
time_t now_timestamp(UtilTimer self)
{
    return mktime(&self->curr_tm);
}


/**
 * @brief   获取当前年份
 */
int now_year(UtilTimer self)
{
    return self->curr_tm.tm_year + 1900;
}


/**
 * @brief   获取当前月份
 * @retval  1-12
 */
int now_month(UtilTimer self)
{
    return self->curr_tm.tm_mon + 1;
}


/**
 * @brief   获取当前日期
 * @retval  1-31
 */
int now_day(UtilTimer self)
{
    return self->curr_tm.tm_mday;
}


/**
 * @brief   获取当前小时
 * @retval  0-23
 */
int now_hour(UtilTimer self)
{
    return self->curr_tm.tm_hour;
}


/**
 * @brief   获取当前分钟
 * @retval  0-59
 */
int now_minute(UtilTimer self)
{
    return self->curr_tm.tm_min;
}


/**
 * @brief   获取当前秒
 * @retval  0-59
 */
int now_second(UtilTimer self)
{
    return self->curr_tm.tm_sec;
}


/**
 * @brief   获取当前星期
 * @retval  1-7
 */
int now_weekday(UtilTimer self)
{
    return self->curr_tm.tm_wday + 1;
}


bool reach_HH_mm(UtilTimer self, int hour, int minute)
{
    if (self == NULL)
        return false;

    if (!past_minute(self))
        return false;

    if (hour != now_hour(self))
        return false;

    if (minute != now_minute(self))
        return false;

    return true;
}


/********** 以上为计时器代码 **********/
