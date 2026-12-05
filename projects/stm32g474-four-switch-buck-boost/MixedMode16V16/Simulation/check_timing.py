"""Exhaustive integer count check for the loaded mixed-mode PWM envelope."""
P, DT, F, A1, PHASE = 18128, 328, 2720000000, 4532, 512
least_q2 = P
least_q4 = P
least_gap = P
ncases = 0
for bp in range(round(.83*P), round(.88*P)+1):
    # Actual independently rounded compare counts: allow +/- one tick of rounding.
    for xp in range(max(round(.10*P), bp-round(.73*P)-1),
                    min(round(.15*P), bp-round(.73*P)+1)+1):
        b1 = bp + DT
        for skew in (-PHASE, 0, PHASE):
            a1 = A1+skew
            a3 = a1 + DT + xp
            # Gate windows relative to Timer B.
            q1=(DT,b1)
            q2=(b1+DT,P)
            q4=(a1+DT,a3)
            assert q1[1] <= q2[0] and q2[0]-q1[1]==DT
            assert q1[0] <= q4[0] < q4[1] <= q1[1]
            assert q4[1]+DT < q2[0]
            assert 0<a1<a3+DT<P
            least_q2=min(least_q2,q2[1]-q2[0])
            least_q4=min(least_q4,q4[1]-q4[0])
            least_gap=min(least_gap,q2[0]-q4[1])
            ncases+=1
print(f"{ncases} discrete duty/skew cases: PASS")
for name, n in [('Q2 min commanded on-window',least_q2),
                ('Q4 min commanded on-window',least_q4),
                ('Q4-off to Q2-on minimum gap',least_gap)]:
    print(f"{name}: {n} counts, {n/F*1e9:.3f} ns")
