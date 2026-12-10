// Cross-build with zig: Open303 defines its own exp10, which clashes with glibc's declaration.
#include <climits>
#include <cstring>
#include <cstdlib>
#include <cmath>
#include <math.h>
#define exp10 o303_exp10
