/*
 * lane_ace.hh - per-lane logical-masking arithmetic for vector AND / OR /
 * shift micro-ops (ACE analysis).  Pure functions: no gem5 dependency, so
 * they can be unit tested on their own (see test_lane_ace.cc).
 *
 * Little-endian host assumed (same as the vector register container).
 *
 * v2: the shift semantics are a parameter (ShiftSem) so the same engine
 * serves RISC-V (count modulo the lane width), ARM NEON immediate shifts
 * (count >= lane width gives 0 / sign) and ARM NEON USHL / SSHL (signed
 * count taken from the low byte of each lane).  Default = v1 behaviour.
 */
#ifndef __CPU_O3_LANE_ACE_HH__
#define __CPU_O3_LANE_ACE_HH__

#include <cstdint>
#include <cstring>

namespace gem5
{
namespace o3
{
namespace laneace
{

enum class Op { And, Or, Shift };

/** How the hardware turns the count operand into a shift distance. */
enum class CountKind
{
    ModWidth,    // distance = count mod L (RISC-V, AArch64 scalar)
    Saturating,  // distance = count, >= L gives 0 / sign
                 // (NEON imm shifts, x86 packed)
    SignedByte   // distance = (int8)count, <0 = right      (NEON USHL / SSHL)
};

struct ShiftSem
{
    CountKind count = CountKind::ModWidth;
    /** Right shifts are arithmetic: a distance >= L leaves the sign bit
     *  (1 live bit) instead of nothing. */
    bool arith = false;
};

inline uint64_t
laneMask(unsigned L)
{
    return L >= 64 ? ~0ULL : ((1ULL << L) - 1);
}

inline uint64_t
loadLane(const uint8_t *base, unsigned i, unsigned L)
{
    uint64_t v = 0;
    std::memcpy(&v, base + (size_t)i * (L / 8), L / 8);
    return v;
}

inline unsigned
ilog2(unsigned x)
{
    unsigned r = 0;
    while (x > 1) { x >>= 1; r++; }
    return r;
}

/** Number of bits of a lane that can still reach the result of a shift
 *  whose raw count is 'raw' (bits shifted out are lost). */
inline int64_t
shiftKeptBits(const ShiftSem &sem, uint64_t raw, unsigned L)
{
    switch (sem.count) {
      case CountKind::ModWidth:
        return (int64_t)L - (int64_t)(raw & (L - 1));
      case CountKind::Saturating:
        if (raw >= L)
            return sem.arith ? 1 : 0;
        return (int64_t)L - (int64_t)raw;
      case CountKind::SignedByte: {
        const int s = (int8_t)(raw & 0xff);
        if (s >= 0)
            return (unsigned)s < L ? (int64_t)L - s : 0;
        const unsigned m = (unsigned)(-s);              // 1 .. 128
        if (m < L)
            return (int64_t)L - m;
        return sem.arith ? 1 : 0;
      }
    }
    return L;
}

/** One physical-register group of the micro-op (all slots reading the
 *  same physical register are merged by the caller). */
struct Src
{
    bool isVec = false;               // vector register (else scalar)
    const uint8_t *bytes = nullptr;   // vector content, first liveBits/8 B
    uint64_t scalar = 0;              // scalar value (when !isVec)
    bool data = false;                // Data role
    bool inverted = false;            // InvertedData role (vandn operand)
    bool count = false;               // ShiftCount role
    bool noMask = false;              // Merge / Flag(v0) / already read:
                                      // never reduced, full credit
};

/** Value of an operand as seen by lane i (already complemented if the
 *  operation complements it, already truncated to the lane width). */
inline uint64_t
laneValue(const Src &s, bool useInverted, uint64_t imm, bool isImm,
          unsigned i, unsigned L)
{
    const uint64_t m = laneMask(L);
    uint64_t v;
    if (isImm)
        v = imm;
    else if (s.isVec)
        v = loadLane(s.bytes, i, L);
    else
        v = s.scalar;
    v &= m;
    if (useInverted)
        v = ~v & m;
    return v;
}

/**
 * ACE bits (in "live bit" units: lanes * L for a vector, <= L for a scalar)
 * that operand group k exposes to this micro-op, or -1 when no reduction
 * applies and the caller must give the full, unmasked credit.
 *
 *   AND : a flip of a bit is seen only where the other operand's bit is 1
 *   OR  : ... only where the other operand's bit is 0
 *   SHIFT, data  : lane keeps L - distance bits (bits shifted out are lost);
 *                  see ShiftSem for how the distance follows from the count
 *   SHIFT, count : ModWidth   log2(L) low bits per lane (all lanes for a
 *                             vector count, once for a scalar count)
 *                  SignedByte 8 bits per lane
 *                  Saturating -1 (full credit)
 *                  none for an immediate
 *
 * hasImm / imm : the instruction's immediate (.vi forms); replaces the
 *                second register operand.
 */
inline int64_t
laneAceBits(int k, const Src *s, int n, Op op, bool hasImm, uint64_t imm,
            unsigned L, unsigned lanes, const ShiftSem &sem = ShiftSem{})
{
    const Src &S = s[k];
    if (S.noMask || L == 0 || lanes == 0)
        return -1;
    if (!(S.data || S.inverted || S.count))
        return -1;
    // One physical register playing two roles (vop v1,v2,v2): unknown
    // "other" value -> full credit.
    if ((S.data || S.inverted) && S.count)
        return -1;
    if (S.isVec && S.bytes == nullptr)
        return -1;

    if (op == Op::Shift) {
        if (S.count) {
            switch (sem.count) {
              case CountKind::ModWidth:
                return S.isVec ? (int64_t)lanes * ilog2(L)
                               : (int64_t)ilog2(L);
              case CountKind::SignedByte: {
                const int64_t per = L < 8 ? L : 8;      // low byte only
                return S.isVec ? (int64_t)lanes * per : per;
              }
              case CountKind::Saturating:
              default:
                return -1;          // every bit of the count can matter
            }
        }
        if (!S.isVec)
            return -1;                      // data operand is always a vector
        // Find the count source.
        const Src *c = nullptr;
        if (!hasImm) {
            for (int j = 0; j < n; j++)
                if (j != k && s[j].count) { c = &s[j]; break; }
            if (!c || (c->isVec && c->bytes == nullptr))
                return -1;
        }
        int64_t bits = 0;
        for (unsigned i = 0; i < lanes; i++) {
            uint64_t cnt = hasImm ? imm : (c->isVec ? loadLane(c->bytes, i, L)
                                                     : c->scalar);
            bits += shiftKeptBits(sem, cnt, L);
        }
        return bits;
    }

    // AND / OR
    const Src *o = nullptr;
    if (!hasImm) {
        for (int j = 0; j < n; j++) {
            if (j == k || !(s[j].data || s[j].inverted))
                continue;
            if (o)
                return -1;                  // more than one other operand
            o = &s[j];
        }
        if (!o || (o->isVec && o->bytes == nullptr))
            return -1;
        if (!S.isVec && !o->isVec)
            return -1;                      // scalar op scalar: not expected
    } else if (!S.isVec) {
        return -1;
    }
    const bool andOp = (op == Op::And);
    const uint64_t m = laneMask(L);
    const bool oInv = o && o->inverted && !o->data;
    auto passes = [&](unsigned i) {
        const uint64_t b = hasImm ? (imm & m)
                                  : laneValue(*o, oInv, 0, false, i, L);
        return andOp ? b : (~b & m);
    };
    if (S.isVec) {
        int64_t bits = 0;
        for (unsigned i = 0; i < lanes; i++)
            bits += __builtin_popcountll(passes(i));
        return bits;
    }
    // scalar operand broadcast to every lane: a bit is seen if ANY lane
    // lets it through
    uint64_t any = 0;
    for (unsigned i = 0; i < lanes; i++)
        any |= passes(i);
    return __builtin_popcountll(any & m);
}

} // namespace laneace
} // namespace o3
} // namespace gem5

#endif // __CPU_O3_LANE_ACE_HH__
