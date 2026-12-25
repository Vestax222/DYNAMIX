// Freestanding definitions for helpers emitted by the Blackfin compiler.
extern "C" unsigned long long field_multiply(unsigned long long, unsigned long long) asm("___muldi3");
extern "C" unsigned field_divide(unsigned, unsigned) asm("___udivsi3");
extern "C" void* field_copy(void*, const void*, unsigned) asm("_memcpy");

unsigned long long field_multiply(unsigned long long a, unsigned long long b) {
    const unsigned loA = static_cast<unsigned>(a);
    const unsigned loB = static_cast<unsigned>(b);
    const unsigned a0 = loA & 65535u, a1 = loA >> 16;
    const unsigned b0 = loB & 65535u, b1 = loB >> 16;
    const unsigned base = a0 * b0;
    const unsigned mid = a1 * b0 + (base >> 16);
    const unsigned carry = (mid & 65535u) + a0 * b1;
    const unsigned low = (carry << 16) | (base & 65535u);
    const unsigned high = a1 * b1 + (mid >> 16) + (carry >> 16)
        + loA * static_cast<unsigned>(b >> 32) + loB * static_cast<unsigned>(a >> 32);
    return (static_cast<unsigned long long>(high) << 32) | low;
}

static inline int leadingZeros(unsigned x){ // x != 0
#if defined(__bfin__)
    if(x>>31)return 0;
    short n16;asm("%h0 = SIGNBITS %1;":"=d"(n16):"d"(x));return n16+1;
#else
    int n = 0;
    if (!(x >> 16)) { n += 16; x <<= 16; }
    if (!(x >> 24)) { n += 8; x <<= 8; }
    if (!(x >> 28)) { n += 4; x <<= 4; }
    if (!(x >> 30)) { n += 2; x <<= 2; }
    if (!(x >> 31)) n += 1;
    return n;
#endif
}

// Restoring division that starts at the first quotient bit that can be set, so it runs once per quotient bit instead of twice per bit of the divisor's range.
static inline __attribute__((always_inline)) unsigned divideCore(unsigned numerator, unsigned divisor) {
    if (!divisor || numerator < divisor) return 0;
    int shift = leadingZeros(divisor) - leadingZeros(numerator);
    divisor <<= shift;
    unsigned quotient = 0;
#if defined(__bfin__)
    // the same restoring division as below, one quotient bit per pass of a zero-overhead loop
    unsigned t; int n = shift + 1;
    asm volatile(
        "LSETUP(1f,2f) LC0 = %[n];\n"
        "1:\t%[t] = %[num] - %[d];\n\t"
        "CC = %[d] <= %[num] (IU);\n\t"
        "IF CC %[num] = %[t];\n\t"
        "%[q] = ROT %[q] BY 1;\n\t" // shifts the quotient and takes the compare bit in one instruction (V469)
        "2:\t%[d] >>= 1;\n"
        : [q] "+d" (quotient), [num] "+d" (numerator), [d] "+d" (divisor), [t] "=&d" (t)
        : [n] "a" (n) : "cc", "LC0", "LT0", "LB0");
#else
    for (int bit = shift; bit >= 0; --bit) {
        if (numerator >= divisor) {
            numerator -= divisor;
            quotient |= 1u << bit;
        }
        divisor >>= 1;
    }
#endif
    return quotient;
}

unsigned field_divide(unsigned numerator, unsigned divisor) { return divideCore(numerator,divisor); }

void* field_copy(void* dest, const void* src, unsigned count) {
    auto* out = static_cast<volatile unsigned char*>(dest);
    auto* in = static_cast<const volatile unsigned char*>(src);
    while (count--) *out++ = *in++;
    return dest;
}

extern "C" int field_signed_divide(int, int) asm("___divsi3");
extern "C" int field_signed_modulo(int, int) asm("___modsi3");

static unsigned magnitude(int value) {
    return value < 0 ? 0u - static_cast<unsigned>(value) : static_cast<unsigned>(value);
}

int field_signed_divide(int numerator, int divisor) {
    unsigned result = divideCore(magnitude(numerator),magnitude(divisor)); // inline: no second call
    if ((numerator < 0) != (divisor < 0)) result = 0u - result;
    return static_cast<int>(result);
}

int field_signed_modulo(int numerator, int divisor) {
    if (!divisor) return 0;
    const unsigned n = magnitude(numerator), d = magnitude(divisor);
    const unsigned result = n - field_divide(n,d) * d;
    return static_cast<int>(numerator < 0 ? 0u - result : result);
}
using U64=unsigned long long;
extern "C" void* zero182(void*,int,unsigned) asm("_memset");
void* zero182(void* p,int c,unsigned n){auto q=(volatile unsigned char*)p;while(n--)*q++=c;return p;}
extern "C" U64 ud182(U64,U64) asm("___udivdi3");
U64 ud182(U64 n,U64 d){if(!d)return 0; if(!((n|d)>>32))return field_divide((unsigned)n,(unsigned)d); U64 b=1,q=0;while(d<=n/2){d+=d;b+=b;}while(b){if(n>=d){n-=d;q|=b;}b>>=1;d>>=1;}return q;}
extern "C" long long sd182(long long,long long) asm("___divdi3");
long long sd182(long long n,long long d){U64 q=ud182(n<0?0-U64(n):n,d<0?0-U64(d):d);return (n<0)!=(d<0)?0-q:q;}
