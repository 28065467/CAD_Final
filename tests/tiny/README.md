# Hand-made test design

4 modules: soft a, b, c (area 100 each) and hard h (10 x 20). Pads p1 (0, 50) and p2 (100, 0).
Nets: {a, b}, {c, h, p1} (h has a pin offset, which must be ignored), {a, p2}.

`legal.fp` (outline 40 x 40): a (0,0,10,10), b (10,0,10,10), c (0,10,10,10), h (20,0,10,20).

Hand computation:
* actual outline = 30 x 20, so whitespace = 1 - 500 / 600 = 16.667 %
* pads are scaled by (30 / 100, 20 / 50) = (0.3, 0.4): p1 -> (0, 20), p2 -> (30, 0)
* centres: a (5,5), b (15,5), c (5,15), h (25,10)
* {a, b}: 10 + 0 = 10; {c, h, p1}: x 0..25, y 10..20 -> 35; {a, p2}: x 5..30, y 0..5 -> 30
* HPWL = 10 + 35 + 30 = **75**

Each other case changes one module of `legal.fp` to break exactly one rule
(`rotated` and `fixed` stay legal: a hard block may be rotated, any module may be pre-placed).
`expected.txt` lists the expected number of violations.
