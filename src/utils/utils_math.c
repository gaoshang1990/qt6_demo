#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <time.h>

#include "utils_math.h"


int util_rand(int min, int max)
{
    static bool seeded = false;
    if (!seeded) {
        srand((unsigned)time(NULL));
        seeded = true;
    }

    if (min >= max)
        return min; /* avoid division by zero or negative */

    return min + rand() % (max - min);
}

/**
 * @brief   return n numbers in range [min, max]
 * @note    The numbers are not guaranteed to be unique.
 */
void util_rand_n(int* dst, int min, int max, int n)
{
    for (int i = 0; i < n; i++) {
        dst[i] = util_rand(min, max);
    }

    util_shell_sort(dst, n);
}

/**
 * @brief   Split a range into n segments with minimum value in each segment
 */
void util_rand_split(int* dst, int range_min, int range_max, int n, int min_value)
{
    if (n == 1) {
        dst[0] = range_max - range_min; /* If n is 1, the whole range is the only segment */
        return;
    }

    range_max -= n * min_value; /* Adjust the max range to account for minimum value in each segment */

    int* rand_points = (int*)malloc((n - 1) * sizeof(int)); /* split to n need n-1 points */
    util_rand_n(rand_points, range_min, range_max, n - 1);

    for (int i = 0; i < n; i++) {
        if (i == 0) {
            dst[i] = rand_points[i] - range_min + min_value; /* First segment from min to first random point */
        }
        else if (i == n - 1) {
            dst[i] = range_max - rand_points[i - 1] + min_value; /* Last segment from last random point to max */
        }
        else {
            dst[i] = rand_points[i] - rand_points[i - 1] + min_value; /* Middle segments between random points */
        }
    }

    free(rand_points);
}

/**
 * @brief   取整, 向上取整
 * @param   num: 需要取整的数字
 */
int util_ceil(double num)
{
    if (num >= 0) {
        return (int)(num + 0.9999999999); /* 向上取整 */
    }
    else {
        return (int)(num); /* 向下取整 */
    }
}

/**
 * @brief   取整, 向下取整
 * @param   num: 需要取整的数字
 */
int util_floor(double num)
{
    if (num >= 0) {
        return (int)(num); /* 向下取整 */
    }
    else {
        return (int)(num - 0.9999999999); /* 向上取整 */
    }
}

/**
 * @brief   取整, 四舍五入
 */
int util_round(double num)
{
    if (num >= 0) {
        return (int)(num + 0.5); /* 向上取整 */
    }
    else {
        return (int)(num - 0.5); /* 向下取整 */
    }
}

int shift_decimal_point(char* szNum, int scaler)
{
    if (szNum == NULL || scaler == 0)
        return 0;

    /* 用 size_t 而非 uint8_t: 字符串超过 255 字节时 (uint8_t)strlen 会静默截断,
     * 导致下面的 pos/len 全部错位 */
    size_t pos; /* Decimal point index */
    size_t len = strlen(szNum);

    for (pos = 0; pos < len; pos++) {
        if (szNum[pos] == '.')
            break;
    }
    if (pos == len) {
        szNum[pos]     = '.'; /* If there is no decimal point, add one at the end */
        szNum[pos + 1] = '\0';
    }

    if (scaler < 0) { /* Move decimal point to the left */
        scaler *= -1;

        size_t nbLeft = pos; /* Number of digits to the left of the decimal point */
        if (szNum[0] == '-' || szNum[0] == '+') {
            nbLeft--;
        }
        size_t nbZero = (nbLeft > (size_t)scaler) ? 0 : (size_t)scaler - nbLeft + 1; /* Number of zeros to be added */
        if (nbZero > 0) {
            int bsign = szNum[0] == '-' || szNum[0] == '+';
            memmove(&szNum[nbZero + bsign], &szNum[bsign], strlen(szNum) + 1); /* If there is a sign, offset by 1 */
            memset(&szNum[bsign], '0', nbZero);
            pos += nbZero;
        }
        for (int i = 0; i < scaler; i++) {
            char tmp       = szNum[pos];
            szNum[pos]     = szNum[pos - 1];
            szNum[pos - 1] = tmp;
            pos--;
        }
    }
    else { /* Move decimal point to the right */
        for (int i = 0; i < scaler; i++) {
            if (szNum[pos + 1] == '\0') {
                szNum[pos + 1] = '0';
                szNum[pos + 2] = '\0';
            }
            char tmp       = szNum[pos];
            szNum[pos]     = szNum[pos + 1];
            szNum[pos + 1] = tmp;
            pos++;
        }
    }

    /* Handle trailing zeros */
    len = strlen(szNum);
    if (len == 0)
        return 0;

    len--;
    while (szNum[len] == '0') {
        szNum[len--] = '\0';
        if (len == 0)
            break;
    }
    if (szNum[len] == '.') {
        szNum[len--] = '\0';
    }

    return 0;
}


int util_shell_sort(int arr[], int len)
{
    for (int gap = len / 2; gap > 0; gap /= 2) {
        for (int i = 0; i < gap; ++i) {
            for (int j = i + gap; j < len; j += gap) {
                int tmp = arr[j];
                int k   = j - gap;
                while (k >= 0 && arr[k] > tmp) {
                    arr[k + gap] = arr[k];
                    k -= gap;
                }
                arr[k + gap] = tmp;
            }
        }
    }

    return 0;
}


int wrap_range(int target, int min, int max)
{
    if (min >= max)
        return target;

    int range  = max - min;
    int offset = target - min;
    int rem    = offset % range;
    if (rem < 0)
        rem += range;

    return min + rem;
}


int clamp_range(int target, int min, int max)
{
    if (min > max)
        return target;

    if (target < min)
        return min;
    else if (target > max)
        return max;
    else
        return target;
}


/* ------------------------------------------------------------------ */
/* ------------------------- 以上为 工具函数 ------------------------- */
/* ------------------------------------------------------------------ */
/* ------------------------- 以下为 随机游走 ------------------------- */
/* ------------------------------------------------------------------ */


struct UtilWalkerImpl {
    uint32_t value;    /* 当前累计值 */
    uint32_t max_step; /* 单次调用的最大增量 */
};


/**
 * @brief   创建随机游走
 * @param   start 初始值
 * @param   max_step 单次调用的增量上限(不含), <= 1 表示不再增长
 * @note    分配失败返回 NULL, 调用方需检查
 * @note    rand() 只能覆盖 [0, RAND_MAX], 超出部分无法体现, 此处截断
 */
UtilWalker walker_new(uint32_t start, uint32_t max_step)
{
    UtilWalker self = (UtilWalker)malloc(sizeof(struct UtilWalkerImpl));
    if (self == NULL)
        return NULL;

    self->value    = start;
    self->max_step = UTIL_MIN(max_step, (uint32_t)RAND_MAX);

    return self;
}


/**
 * @brief   销毁随机游走
 */
void walker_del(UtilWalker self)
{
    if (self)
        free(self);
}


/**
 * @brief   在当前值上叠加一个 [0, max_step) 的随机增量, 返回叠加后的值
 * @note    值单调不减; 命中 0 时本次不变
 * @note    max_step <= 1 时区间为空, 恒为 0, 即不再增长
 * @note    叠加到 UINT32_MAX 后饱和, 不再增长, 也不回绕,
 *          调用方因此可以安全地用 cur - prev 反推增量
 */
uint32_t walker_next(UtilWalker self)
{
    if (self == NULL)
        return 0;

    uint32_t step = (uint32_t)util_rand(0, (int)self->max_step);

    if (self->value > UINT32_MAX - step)
        self->value = UINT32_MAX;
    else
        self->value += step;

    return self->value;
}


/**
 * @brief   返回当前累计值, 不推进
 */
uint32_t walker_cur(UtilWalker self)
{
    if (self == NULL)
        return 0;

    return self->value;
}


/**
 * @brief   重置累计值, 增量上限保持不变
 * @return  0 成功, -1 失败
 */
int walker_reset(UtilWalker self, uint32_t start)
{
    if (self == NULL)
        return -1;

    self->value = start;

    return 0;
}


/* ------------------------------------------------------------------ */
/* ------------------------- 以上为 随机游走 ------------------------- */
/* ------------------------------------------------------------------ */
/* ------------------------- 以下为 统计单元 ------------------------- */
/* ------------------------------------------------------------------ */


/**
 * @brief   统计单元
 * @note    size > 0 时为滑动窗口, 新样本写入后淘汰最旧的; size <= 0 时无限累加
 * @note    已知取舍, 都是刻意的:
 *          - output.sum 增量维护(加新样本、减被淘汰的样本)。长期运行的窗口会累积
 *            浮点漂移; 每次从 priv.his 重算可消除, 但代价是 O(size)/push。
 *          - min/max 沿用上一次的值, 只在被淘汰的样本恰好等于极值时才重扫整窗,
 *            所以 push 是 O(1); 最坏情况(极值反复交替)退化为 O(size)。
 *            上单调队列能把摊还复杂度压回 O(1), 但要多一个 size 大小的下标数组,
 *            这个库用不上。
 */
struct UtilStatImpl {
    struct {
        int size; /* 窗口容量, 0 = 无限累加 */
    } setting;

    struct {
        double value; /* 最近一次送入的样本: 数据入口, 不是统计量 */
    } input;

    struct {
        double min;
        double max;
        double sum; /* avg 是派生量, 由 stat_avg() 现算 sum / cnt */
    } output;

    struct {
        int     cnt;  /* 当前窗口内的样本数, 0 表示窗口为空 */
        int     head; /* 下一个写入槽位, 到 setting.size 回绕 */
        double* his;  /* 仅 size > 0 时分配, 否则为 NULL */
    } priv; /* 私有变量 */
};

/**
 * @brief   创建统计单元
 * @param   size 统计窗口大小, 0-一直统计, 直至上限(INT32_MAX); 负值按 0 处理
 * @return  统计单元句柄, 分配失败返回 NULL, 调用方需检查
 */
UtilStat stat_new(int size)
{
    UtilStat self = (UtilStat)malloc(sizeof(struct UtilStatImpl));
    if (self == NULL)
        return NULL;

    memset(self, 0, sizeof(struct UtilStatImpl));

    /* Normalize here rather than at every read site: a negative size left in
     * setting.size skips the size == 0 guard in stat_variance() and sends it
     * walking off a NULL priv.his */
    if (size < 0)
        size = 0;

    self->setting.size = size;

    if (size > 0) {
        self->priv.his = (double*)malloc(size * sizeof(double));
        if (self->priv.his == NULL) { /* 历史缓冲也要得, 不能留半个对象给调用方 */
            free(self);
            return NULL;
        }
    }

    return self;
}


/**
 * @brief   销毁统计单元
 */
void stat_del(UtilStat self)
{
    if (self == NULL)
        return;

    if (self->priv.his)
        free(self->priv.his);

    free(self);
}

/**
 * @brief   重扫整个窗口求最小值
 * @note    仅在"被淘汰的样本正是当前最小值"时调用; 调用点保证 his 已经是新窗口
 */
static double _min_of_window(UtilStat self)
{
    double min = self->priv.his[0];

    for (int i = 1; i < self->setting.size; i++)
        min = UTIL_MIN(min, self->priv.his[i]);

    return min;
}


/**
 * @brief   重扫整个窗口求最大值
 * @note    仅在"被淘汰的样本正是当前最大值"时调用; 调用点保证 his 已经是新窗口
 */
static double _max_of_window(UtilStat self)
{
    double max = self->priv.his[0];

    for (int i = 1; i < self->setting.size; i++)
        max = UTIL_MAX(max, self->priv.his[i]);

    return max;
}


/**
 * @brief   重置统计单元, 清空窗口内的全部数据
 * @note    会清零历史缓冲, 否则滑窗启动后下一次 push 会拿一个早已过期的槽位算极值
 * @note    重置后 cnt 归 0, 下一个样本的 avg 即其自身, 不会被稀释
 * @note    不清 input.value: 它是数据入口而非统计量, stat_cur() 需要保留最后送入的样本
 * @return  0 成功, -1 失败
 */
int stat_reset(UtilStat self)
{
    if (self == NULL)
        return -1;

    self->output.min = 0;
    self->output.max = 0;
    self->output.sum = 0;

    self->priv.cnt  = 0;
    self->priv.head = 0;

    if (self->priv.his)
        memset(self->priv.his, 0, self->setting.size * sizeof(double));

    return 0;
}


int stat_push(UtilStat self, double value)
{
    if (self == NULL)
        return -1;

    const bool windowed = self->setting.size > 0;

    /* cnt 只有无限累加模式才会一路涨; 在这里封顶是为了不让它有符号溢出成 UB
     * (那会让 avg 翻符号)。这是道硬天花板而非合理的上限: 真到这个样本量时,
     * sum 的整数精度早就丢光了 */
    if (!windowed && self->priv.cnt >= INT32_MAX)
        stat_reset(self);

    /* 窗口已装满, 最旧的样本即将被淘汰 */
    const bool   evicting = windowed && (self->priv.cnt == self->setting.size);
    const double evicted  = evicting ? self->priv.his[self->priv.head] : 0.0;

    /* 先占槽位再算统计量: 下面每一步读到的 his 都已经是成形的新窗口,
     * _min_of_window() 才能直接顺序扫, 各步骤之间也不再有时序约束 */
    if (windowed) {
        self->priv.his[self->priv.head] = value;
        if (++self->priv.head >= self->setting.size)
            self->priv.head = 0;
    }

    if (!evicting)
        self->priv.cnt++;

    if (self->priv.cnt == 1) { /* 窗口里只有一个样本, 没有可继承的极值 */
        self->output.min = value;
        self->output.max = value;
    }
    else {
        /* 沿用旧极值只在"产生它的那份样本还在窗口里"时成立 */
        self->output.min = (evicting && self->output.min == evicted)
                               ? _min_of_window(self)
                               : UTIL_MIN(self->output.min, value);
        self->output.max = (evicting && self->output.max == evicted)
                               ? _max_of_window(self)
                               : UTIL_MAX(self->output.max, value);
    }

    self->output.sum += value - evicted;
    self->input.value  = value;

    return 0;
}


double stat_min(UtilStat self)
{
    return (self == NULL) ? 0 : self->output.min;
}


double stat_max(UtilStat self)
{
    return (self == NULL) ? 0 : self->output.max;
}


double stat_avg(UtilStat self)
{
    if (self == NULL || self->priv.cnt <= 0)
        return 0;

    return self->output.sum / self->priv.cnt;
}


double stat_sum(UtilStat self)
{
    return (self == NULL) ? 0 : self->output.sum;
}


double stat_cur(UtilStat self)
{
    return (self == NULL) ? 0 : self->input.value;
}


/**
 * @brief   计算方差
 * @note    非滑动窗口(size <= 0)不支持, 返回 0 并向 stdout 输出提示
 * @note    窗口为空(尚未 push, 或刚 reset 过)同样返回 0: 除以 cnt == 0 会得到 NaN
 * @note    每次从 his 全量重算是刻意的: 增量维护平方和的数值误差比 O(size)
 *          重扫更大, 而这里不是热点路径
 */
double stat_variance(UtilStat self)
{
    if (self == NULL)
        return 0;

    if (self->setting.size <= 0) {
        printf("not support non sliding window\n");
        return 0;
    }

    /* defensive: stat_new() normalizes size and only allocates his for
     * size > 0, so this can only trip if the struct was hand-built */
    if (self->priv.his == NULL)
        return 0;

    if (self->priv.cnt <= 0)
        return 0;

    const double avg = stat_avg(self);

    double variance = 0;
    for (int i = 0; i < self->priv.cnt; i++) {
        const double diff = self->priv.his[i] - avg;
        variance += diff * diff;
    }

    return variance / self->priv.cnt;
}


/* ------------------------------------------------------------------ */
/* ------------------------- 以上为 统计单元 ------------------------- */
/* ------------------------------------------------------------------ */
/* ------------------------- 以下为 三角函数 ------------------------- */
/* ------------------------------------------------------------------ */


#ifndef M_PI
#  define M_PI 3.14159265358979323846
#endif


static const float _sin_tab[] = {
    0.000000f, 0.017452f, 0.034899f, 0.052336f, 0.069756f, 0.087156f, 0.104528f, 0.121869f, 0.139173f, 0.156434f, 0.173648f,
    0.190809f, 0.207912f, 0.224951f, 0.241922f, 0.258819f, 0.275637f, 0.292372f, 0.309017f, 0.325568f, 0.342020f, 0.358368f,
    0.374607f, 0.390731f, 0.406737f, 0.422618f, 0.438371f, 0.453990f, 0.469472f, 0.484810f, 0.500000f, 0.515038f, 0.529919f,
    0.544639f, 0.559193f, 0.573576f, 0.587785f, 0.601815f, 0.615661f, 0.629320f, 0.642788f, 0.656059f, 0.669131f, 0.681998f,
    0.694658f, 0.707107f, 0.719340f, 0.731354f, 0.743145f, 0.754710f, 0.766044f, 0.777146f, 0.788011f, 0.798636f, 0.809017f,
    0.819152f, 0.829038f, 0.838671f, 0.848048f, 0.857167f, 0.866025f, 0.874620f, 0.882948f, 0.891007f, 0.898794f, 0.906308f,
    0.913545f, 0.920505f, 0.927184f, 0.933580f, 0.939693f, 0.945519f, 0.951057f, 0.956305f, 0.961262f, 0.965926f, 0.970296f,
    0.974370f, 0.978148f, 0.981627f, 0.984808f, 0.987688f, 0.990268f, 0.992546f, 0.994522f, 0.996195f, 0.997564f, 0.998630f,
    0.999391f, 0.999848f, 1.000000f};


double degree2radian(double degree)
{
    return degree * M_PI / 180;
}


double radian2degree(double radian)
{
    return radian * 180 / M_PI;
}


float fast_sin(int angle)
{
    int n_ang = wrap_range(angle, 0, 360);

    if (n_ang <= 90)
        return _sin_tab[n_ang];
    else if (n_ang <= 180)
        return _sin_tab[180 - n_ang];
    else if (n_ang <= 270)
        return -_sin_tab[n_ang - 180];
    else
        return -_sin_tab[360 - n_ang];
}


float fast_cos(int angle)
{
    int n_ang = wrap_range(angle, 0, 360);

    if (n_ang <= 90)
        return _sin_tab[90 - n_ang];
    else if (n_ang <= 180)
        return -_sin_tab[n_ang - 90];
    else if (n_ang <= 270)
        return -_sin_tab[270 - n_ang];
    else
        return _sin_tab[n_ang - 270];
}


/* ------------------------------------------------------------------ */
/* ------------------------- 以上为 三角函数 ------------------------- */
/* ------------------------------------------------------------------ */
