#include "common.h"
enum { BANDS = 5 };
static const int hz[BANDS] = {80, 250, 1000, 4000, 12000};
typedef struct {
    double b0, b1, b2, a1, a2;
} Coeff;
typedef struct {
    Coeff f[BANDS];
    double gain;
} Settings;
typedef struct {
    double z[2][BANDS][2];
    Settings now;
} EQ;

static Settings design(const int db[BANDS], int preamp) {
    Settings s = {.gain = pow(10, preamp / 20.)};
    for (int i = 0; i < BANDS; i++) {
        double w = 2 * 3.141592653589793 * hz[i] / RATE;
        double a = pow(10, db[i] / 40.), alpha = sin(w) / 2, norm = 1 + alpha / a;
        double b1 = -2 * cos(w) / norm;
        s.f[i] =
            (Coeff){(1 + alpha * a) / norm, b1, (1 - alpha * a) / norm, b1, (1 - alpha / a) / norm};
    }
    return s;
}

static void equalize(EQ *eq, const Settings *target, float *audio, unsigned frames) {
    for (unsigned n = 0; n < frames; n++) {
        eq->now.gain += .002 * (target->gain - eq->now.gain);
        double x[2] = {audio[2 * n] * eq->now.gain, audio[2 * n + 1] * eq->now.gain};
        for (int i = 0; i < BANDS; i++) {
            Coeff *f = &eq->now.f[i];
#define SMOOTH(k) f->k += .002 * (target->f[i].k - f->k)
            SMOOTH(b0);
            SMOOTH(b1);
            SMOOTH(b2);
            SMOOTH(a1);
            SMOOTH(a2);
#undef SMOOTH
            for (int c = 0; c < 2; c++) {
                double *z = eq->z[c][i];
                double y = f->b0 * x[c] + z[0];
                z[0] = f->b1 * x[c] - f->a1 * y + z[1];
                z[1] = f->b2 * x[c] - f->a2 * y;
                x[c] = y;
            }
        }
        for (int c = 0; c < 2; c++)
            audio[2 * n + c] = fmin(1, fmax(-1, x[c]));
    }
}
