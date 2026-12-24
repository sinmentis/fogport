// 淫人王 brawl ring floor (docs/systems/BRAWL_ARENA.md §视觉), the one custom node of /Game/Lockdown/Brawl/Materials/M_LDBrawlFloor
// built by the LDBrawlArenaMap commandlet. Plan coordinates in cm round the arena centre, +X east, +Y south (north is -Y).
// Inputs: WP world position; Centre (x, y, z, yaw deg); Ring (ring radius, live boundary radius, gaps 0/1, rails down 0/1);
// Geo (pillar ring, pillar radius, entry ring, gap half angle rad); SeatA / SeatB (seat tint, alpha 1 when a fighter stands
// there); Live (0/1); Pillars (0/1); T time (s); Accent the ring's own colour (sprayed outside the rail only).
// Returns base colour; additional outputs Rough (roughness) and Emis (emissive).
// Everything here is grey or white: the seat tints are the only colours a fighter stands on.
float2 P = WP.xy - Centre.xy;
float Yaw = radians(Centre.w);
float cy = cos(Yaw), sy = sin(Yaw);
P = float2(P.x * cy + P.y * sy, -P.x * sy + P.y * cy);
float R = Ring.x, Bound = Ring.y;
float Dist = length(P);
float Ang = atan2(P.y, P.x);

// Hash noise for wear and wet patches.
#define LDH(q) frac(sin(dot(q, float2(127.1, 311.7))) * 43758.5453)
float2 Q = P / 90.0;
float2 I0 = floor(Q), F0 = frac(Q);
float2 U = F0 * F0 * (3.0 - 2.0 * F0);
float N1 = lerp(lerp(LDH(I0), LDH(I0 + float2(1, 0)), U.x), lerp(LDH(I0 + float2(0, 1)), LDH(I0 + float2(1, 1)), U.x), U.y);
Q = P / 23.0; I0 = floor(Q); F0 = frac(Q); U = F0 * F0 * (3.0 - 2.0 * F0);
float N2 = lerp(lerp(LDH(I0), LDH(I0 + float2(1, 0)), U.x), lerp(LDH(I0 + float2(0, 1)), LDH(I0 + float2(1, 1)), U.x), U.y);
Q = P / 4.0; I0 = floor(Q);
float Grit = LDH(I0);
float Noise = N1 * 0.65 + N2 * 0.35;
// Six turned octaves (each rotated 37 degrees from the last), for the shapes with an edge: a single square-celled octave shows
// its grid the moment it is cut to one.
float Cloud = 0.0, CloudAmp = 0.5, CloudSum = 0.0;
Q = P / 170.0 + 11.7;
[unroll] for (int o = 0; o < 6; o++)
{
    I0 = floor(Q); F0 = frac(Q); U = F0 * F0 * F0 * (F0 * (F0 * 6.0 - 15.0) + 10.0);
    Cloud += CloudAmp * lerp(lerp(LDH(I0), LDH(I0 + float2(1, 0)), U.x), lerp(LDH(I0 + float2(0, 1)), LDH(I0 + float2(1, 1)), U.x), U.y);
    CloudSum += CloudAmp;
    CloudAmp *= 0.55;
    Q = float2(Q.x * 0.7986 - Q.y * 0.6018, Q.x * 0.6018 + Q.y * 0.7986) * 2.07 + 5.3;
}
Cloud /= CloudSum;

// Ground: wet back-street asphalt outside, a worn concrete slab inside the ring.
float Inside = 1.0 - smoothstep(R - 2.0, R + 2.0, Dist);
float3 Asphalt = float3(0.03, 0.03, 0.033) * (0.92 + 0.16 * Noise) * (0.95 + 0.1 * Grit);
float3 Slab = float3(0.042, 0.041, 0.04) * (0.88 + 0.2 * Noise) * (0.95 + 0.1 * Grit);
float3 Col = lerp(Asphalt, Slab, Inside);
// Puddles: low, mirror-smooth patches on the asphalt (they catch the key light and the bulbs).
float Wet = smoothstep(0.5, 0.68, Cloud) * (1.0 - Inside);
Rough = lerp(lerp(0.8, 0.66, Inside), 0.34, Wet);
Col *= lerp(1.0, 0.9, Wet);
// Wide stains and worn-through patches, so the slab is never one flat grey; a lit middle falling off to the rail.
Q = P / 310.0 + 7.3; I0 = floor(Q); F0 = frac(Q); U = F0 * F0 * (3.0 - 2.0 * F0);
float N0 = lerp(lerp(LDH(I0), LDH(I0 + float2(1, 0)), U.x), lerp(LDH(I0 + float2(0, 1)), LDH(I0 + float2(1, 1)), U.x), U.y);
float Stain = smoothstep(0.35, 0.72, N0 * 0.55 + Cloud * 0.45);
Col *= lerp(1.22, 0.6, Stain);
Rough = lerp(Rough, Rough - 0.16, Stain * Inside);
Col *= lerp(1.0, lerp(1.12, 0.74, saturate(Dist / R)), Inside);
// Scuffs: short dark skids where feet turned, thickest between the corners and the middle.
float2 SkidP = float2(P.x * 0.82 + P.y * 0.57, -P.x * 0.57 + P.y * 0.82);
float2 SkidC = SkidP / float2(120.0, 16.0);
float SkidH = LDH(floor(SkidC) + 3.1);
float2 SkidF = abs(frac(SkidC) - 0.5);
float Skid = step(0.86, SkidH) * (1.0 - smoothstep(0.25, 0.48, SkidF.x)) * (1.0 - smoothstep(0.12, 0.38, SkidF.y)) * Inside * smoothstep(0.3, 0.6, N2);
Col *= 1.0 - 0.5 * Skid;
// Slab joints: a 1.75 m grid of hairline cracks inside the ring.
float2 Cell = abs(frac(P / 175.0 + 0.5) - 0.5) * 175.0;
float Joint = (1.0 - smoothstep(0.6, 1.6, min(Cell.x, Cell.y))) * Inside;
Col *= 1.0 - 0.45 * Joint;

float Paint = 0.0;          // white paint coverage
float Hazard = 0.0;         // black of the hazard stripes
Emis = float3(0, 0, 0);
// Paint wear: patchy dropout so the lines read hand-painted.
float Wear = smoothstep(0.25, 0.55, N2 * 0.7 + Grit * 0.3);

// The ring line: a 14 cm white band just inside the rail.
float Line = 1.0 - smoothstep(6.0, 8.0, abs(Dist - (R - 9.0)));
// Tick marks every 15 degrees just inside the line.
float TickA = abs(frac(Ang / (3.14159265 / 12.0) + 0.5) - 0.5) * (3.14159265 / 12.0) * Dist;
float Tick = (1.0 - smoothstep(2.0, 3.0, TickA)) * step(R - 50.0, Dist) * step(Dist, R - 18.0);
Paint = max(Paint, Line);
Paint = max(Paint, Tick * 0.8);

// Gaps: black-and-white chevrons pointing out through each opening, on the floor from inside the line to well outside.
float GapHalf = Geo.w;
[unroll] for (int g = 0; g < 4; g++)
{
    float A = -1.5707963 + 1.5707963 * g;
    float2 Out = float2(cos(A), sin(A));
    float2 Side = float2(-Out.y, Out.x);
    float Along = dot(P, Out);
    float Across = dot(P, Side);
    float HalfW = R * sin(GapHalf);
    float GapBand = step(abs(Across), HalfW - 8.0) * step(R - 60.0, Along) * (1.0 - smoothstep(R + 20.0, R + 60.0, Along));
    float Chev = frac((Along - abs(Across) * 0.7) / 34.0);
    float Stripe = step(0.5, Chev);
    Paint = max(Paint, GapBand * Stripe * Ring.z);
    Hazard = max(Hazard, GapBand * (1.0 - Stripe) * Ring.z);
}
// With the gaps closed the ring line runs through them unbroken (the hazard paint is gated by Ring.z above).

// Centre crown: the 淫人王 mark, a thin circle and a three-point crown glyph.
float CentreRing = 1.0 - smoothstep(2.5, 4.0, abs(Dist - 120.0));
float2 C = P / 82.0;
// Crown: a band (y in [0.15, 0.45]) under three spikes reaching y = -0.55 at x = -0.6, 0, 0.6.
float Band = step(abs(C.x), 0.75) * step(0.15, C.y) * step(C.y, 0.45);
float Spikes = 0.0;
[unroll] for (int k = -1; k <= 1; k++)
{
    float cx = 0.6 * k;
    float h = (k == 0) ? -0.62 : -0.48;
    float w = 0.3 * saturate((C.y - h) / (0.15 - h));
    Spikes = max(Spikes, step(abs(C.x - cx), w) * step(h, C.y) * step(C.y, 0.15));
}
float Crown = saturate(Band + Spikes);
Paint = max(Paint, CentreRing * 0.85);
Paint = max(Paint, Crown * 0.9);

// Pillar footprints: a painted collar round each pillar (shows where they stand even when they are lowered away).
float Collar = 0.0;
[unroll] for (int p = 0; p < 4; p++)
{
    float A = -0.78539816 + 1.5707963 * p;
    float2 Pc = float2(cos(A), sin(A)) * Geo.x;
    float D = length(P - Pc);
    Collar = max(Collar, 1.0 - smoothstep(2.5, 4.0, abs(D - (Geo.y + 14.0))));
}
Paint = max(Paint, Collar * lerp(0.35, 0.8, Pillars));

// Corners: each entry point's pad, a filled disc in the seat tint ringed in white; side 0 a disc, side 1 a square, so the
// two corners differ by shape too.
float2 EA = float2(cos(2.35619449), sin(2.35619449)) * Geo.z;
float2 EB = float2(cos(-0.78539816), sin(-0.78539816)) * Geo.z;
float DA = length(P - EA);
float2 SB = abs(P - EB);
float DB = max(SB.x, SB.y);
float PadA = 1.0 - smoothstep(48.0, 50.0, DA);
float PadB = 1.0 - smoothstep(42.0, 44.0, DB);
float RimA = (1.0 - smoothstep(3.0, 4.5, abs(DA - 56.0)));
float RimB = (1.0 - smoothstep(3.0, 4.5, abs(DB - 50.0)));
float3 TintA = lerp(float3(0.16, 0.16, 0.16), SeatA.rgb, SeatA.a);
float3 TintB = lerp(float3(0.16, 0.16, 0.16), SeatB.rgb, SeatB.a);
Col = lerp(Col, TintA * 0.9, PadA * 0.92);
Col = lerp(Col, TintB * 0.9, PadB * 0.92);
Emis += TintA * PadA * SeatA.a * 0.35 + TintB * PadB * SeatB.a * 0.35;
Paint = max(Paint, max(RimA, RimB));

// Spray paint outside the rail in the ring's own colour: a ragged band with drips of overspray, never inside the line.
float SprayBand = smoothstep(R + 14.0, R + 40.0, Dist) * (1.0 - smoothstep(R + 60.0, R + 170.0 + 140.0 * Cloud, Dist));
float Spray = SprayBand * smoothstep(0.52, 0.72, Cloud) * (0.8 + 0.2 * Grit);
Col = lerp(Col, Accent.rgb * 0.09, Spray * 0.55);
Emis += Accent.rgb * Spray * 0.004;

// Paint and hazard over the ground.
float PaintMask = Paint * lerp(0.55, 1.0, Wear);
Col = lerp(Col, float3(0.5, 0.5, 0.48), PaintMask);
Col = lerp(Col, float3(0.012, 0.012, 0.013), Hazard * 0.95);
Rough = lerp(Rough, 0.5, PaintMask);
Emis += float3(0.012, 0.012, 0.011) * PaintMask;

// Live boundary: while it is inside the ring (the shrink), a glowing line at it and a dark hatch beyond it; and once the
// rails are down the ring line itself glows, since the whole edge is out.
float Shrinking = step(Bound, R - 1.0);
float Edge = Shrinking > 0.5 ? Bound : R - 9.0;
float Glow = 1.0 - smoothstep(6.0, 14.0, abs(Dist - Edge));
float Pulse = 0.75 + 0.25 * sin(T * 6.2831853 * 1.2);
float Lit = max(Shrinking, Ring.w);
Emis += float3(1.0, 0.97, 0.92) * Glow * Lit * 16.0 * Pulse;
float Beyond = step(Bound, Dist) * Shrinking * step(Dist, R + 2.0);
float Hatch = step(0.5, frac((P.x + P.y) / 36.0));
Col = lerp(Col, Col * 0.35, Beyond * (0.5 + 0.5 * Hatch));

// An idle ring is a little darker.
Col *= lerp(0.8, 1.0, Live);
Emis *= lerp(0.5, 1.0, Live);
Rough = saturate(Rough);
return Col;
