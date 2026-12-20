// M_LDAimTarget's custom node (Scripts/MakeAimTargetMaterial.py): a port of the PO-approved targeting prototype, style B
// (Artifacts/ux-candidates/aim-vfx-redesign/targeting-v2/b.html, fragment shader `fs`; PO 2026-12-19), drawn as a post-process
// after the tone mapper. The prototype composites over an engine screenshot in display space; so does this pass, over the
// tone-mapped frame (Plate), with the prototype's own formula: plate*(1-SH*.7)*(1-A*.38)*(1+GL*1.15) + C*.9. Its colours are
// display values and land on screen as the prototype shows them (no tone mapper after this pass).
// Units are the prototype's screen pixels at 1920 wide: ground cm times PxPerCm. Shape-local q.x runs east (screen right)
// for circles and along the heading for cones, corridors and tethers.
// Inputs: WP (the pixel's world position from the scene depth), Cam (camera position), Plate (tone-mapped scene colour),
// Nrm (scene world normal), UV (viewport UV), VS (view size px), T (time), Marks (the mark table: ALDAimDecalsActor writes
// nine float4 columns per mark, one mark per texel row), Tune (PxPerCm, Opacity, Gain, LineWidth), Tune2 (Halo, RimGlow,
// Fill, Underlay), Tune3 (Margin, Curtain, Motes, MarkCount). PI is the engine's (Common.ush).
// Each mark's ground layer is drawn where the view ray meets its ground plane, and only on pixels whose scene surface is that
// ground (bodies and walls above it stay clean); its depth layers (the light curtain, rising motes, the thrown arc's beads,
// the beam and orb) are sheets and points in 3D, hidden behind nearer scene surfaces. Overlapping marks combine by maximum,
// so overlapping landings never stack brightness.
// Every exp() argument is kept <= 0 (an inf*0 is NaN).
// Cost (Artifacts/ux-candidates/aim-vfx-redesign/perf/README.md): every noise, Voronoi and loop runs only where its result is
// not multiplied by an exact zero (outside a shape's inside or fill mask, off the ground, beyond the reach of a band), and the
// standing layers' loops only where a curtain sheet, a mote or a bead can come within the distance at which their glow falls
// under 1e-5 (Lipschitz bounds from the pixel's ground point): the same picture for a fraction of the work.
struct FLDAimTarget
{
    float AA;
    float LW;      // line width scale (Tune.w)
    float HALO;    // silhouette halo (Tune2.x)
    float RIM;     // energy rim glow (Tune2.y)
    float FILL;    // charge fill and cracks (Tune2.z)
    float MG;      // decoration margin scale (Tune3.x)
    float LITE;    // a secondary mark (a fanned landing): boundary and ground light only
    float THR;     // 1 for a threat (another's warning): its boundary is the broken hazard edge, never the own clean rim
    float POP;     // a threat's first-frame pop (1 when it appears, gone within about 0.15 s)
    float FIN;     // how far (px) the own filament's ground light reaches inside its outline (40; the small reticle 14)
    float T;
    float3 C;
    float A;
    float SH;
    float3 GL;
    float3 gCol, gHot;
    int gS; float gR, gHW, gL, gW;
    // The mark's frame and the view ray: camera, direction, distance to the scene surface, to this mark's ground plane.
    // VK: the screen length of a vertical cm against a ground cm across the view (the prototype draws heights in screen px:
    // at the game camera's 60 deg pitch about .5, from the view ray).
    float3 Cam, Dir; float SD, TG, GZ, PX, VK; float2 Ctr; float Head, cH, sH; bool Turn; float2 SPX;

    float sat(float x) { return saturate(x); }
    float gmod(float x, float y) { return x - y * floor(x / y); }
    float hash(float2 p) { p = frac(p * float2(123.34, 456.21)); p += dot(p, p + 45.32); return frac(p.x * p.y); }
    float vnoise(float2 p)
    {
        float2 i = floor(p), f = frac(p); f = f * f * (3. - 2. * f);
        return lerp(lerp(hash(i), hash(i + float2(1, 0)), f.x), lerp(hash(i + float2(0, 1)), hash(i + float2(1, 1)), f.x), f.y);
    }
    float fbm(float2 p) { float v = 0., a = .5; for (int i = 0; i < 4; i++) { v += a * vnoise(p); p = p * 2.03 + 17.; a *= .5; } return v; }
    float ease(float x) { x = sat(x); return x * x * (3. - 2. * x); }
    float easeOut(float x) { x = sat(x); return 1. - pow(1. - x, 3.); }
    float band(float d, float w) { w *= LW; return 1. - smoothstep(w - AA, w + AA, abs(d)); }
    float rr(float r, float lo, float hi) { return smoothstep(lo - AA, lo + AA, r) * (1. - smoothstep(hi - AA, hi + AA, r)); }
    float segs(float a, float n, float duty, float r)
    {
        float f = abs(frac(a * n / (2. * PI)) - .5);
        float d = (f - duty * .5) * (2. * PI * r / n); return 1. - smoothstep(-AA, AA, d);
    }
    float snapRot(float t, float period, float stepAng) { float k = floor(t / period), f = frac(t / period); return (k + ease(f / .35)) * stepAng; }
    float2 rot(float2 p, float a) { float c = cos(a), s = sin(a); return float2(c * p.x + s * p.y, -s * p.x + c * p.y); }
    void add(float3 col, float m) { C += col * m; A += m * .55; }
    // A dash of the threat's broken boundary along an outline parameter ph (px): 18 px period, 60 % lit.
    float dashAt(float ph) { float f = abs(frac(ph / 18.) - .5) * 18.; return 1. - smoothstep(5.4 - AA, 5.4 + AA, f); }
    // The threat's boundary (round 4: told apart from the own mark by structure, not only hue, for every element and for
    // colour-blind players): the broken hazard rim (dash), a band of marching diagonal hazard stripes just inside it, and
    // on its first frames a ring snapping in from outside onto it. d: the signed distance to the outline (px, < 0 inside).
    // Every term is an exact zero outside -17 < d < 6 + 40 * POP (the rim band, the stripe band and the pop ring).
    bool nearHazard(float d) { return d > -17. && d < 6. * LW + 2. * AA + 40. * POP; }
    void hazardEdge(float2 q, float d, float dash, float3 col, float3 hot, float v)
    {
        if (!nearHazard(d)) { return; }
        float lift = 1. + .6 * POP;
        add(hot, band(d, 2.) * dash * v * lift);
        float hb = rr(-d, 3., 15.);
        if (hb > 0.)
        {
            float s = abs(frac((q.x + q.y) * .0505 - T * .9) - .5) * 14.;
            add(col, hb * (1. - smoothstep(3.2 - AA, 3.2 + AA, s)) * .85 * v * lift);
        }
        if (POP > .01) { add(hot, band(d - 34. * POP, 2.5) * POP * 1.2); }
    }

    // World <-> the mark's local prototype pixels.
    float2 local(float2 xy) { float2 q = (xy - Ctr) * PX; return Turn ? float2(cH * q.x + sH * q.y, -sH * q.x + cH * q.y) : q; }
    float2 unlocal(float2 q) { return (Turn ? rot(q, -Head) : q) / PX + Ctr; }
    // A prototype screen height (px) as world cm up.
    float upCm(float px) { return px / (PX * VK); }
    // The view ray's distance (prototype px at this pixel's depth) to world point P; vis 0 when P is behind the scene surface.
    float rayDist(float3 P, out float vis)
    {
        float3 v = P - Cam; float t = dot(v, Dir); vis = step(0., t) * step(t, SD + 5.);
        return length(v - Dir * t) * PX * (TG / max(t, 1.));
    }

    // ---------- Circular AoE ----------
    void aoe(float2 q, float R, float3 col, float3 hot, float t, float reveal, float charge)
    {
        float r = length(q), a = atan2(q.y, q.x), u = r / R; float2 dir = q / max(r, 1e-3);
        float v1 = easeOut(reveal * 2.2), v2 = easeOut(reveal * 2.2 - .5), v3 = easeOut(reveal * 2.2 - 1.);
        float Rv = R * lerp(.86, 1., v1);
        float inside = 1. - smoothstep(R - AA, R + AA, r);
        float rimDash = 1.;
        if (THR > .5) { if (nearHazard(r - Rv)) { rimDash = segs(a, max(8., floor(2. * PI * Rv / 18.)), .6, r); hazardEdge(q, r - Rv, rimDash, col, hot, v1); } }
        else { add(hot, band(r - Rv, 1.5) * v1); }
        add(col, exp(-abs(r - Rv) / 9.) * .38 * HALO * v1);
        if (inside > 0.)
        {
            float n = fbm(q * .024 - dir * t * .6 + 3.);
            add(col, inside * exp(-max(1. - u, 0.) * 9.) * (.06 + .60 * n * n) * RIM * v2);
            add(col, inside * exp(-max(1. - u, 0.) * 20.) * .35 * RIM * v1);
        }
        if (LITE < .5)
        {
            // the 12 majors of the tick ring and a weak scanner sweep
            float tM = THR > .5 ? 0. : segs(a, 12., .035, r) * rr(r, R * .885, R * .968);
            float sw = pow(frac(a / (2. * PI) - t * .16), 7.);
            add(col, (tM * .55) * (.6 + 1.2 * sw) * v2);
            add(col, sw * inside * smoothstep(.2, 1., u) * .07 * v3);
            // outer bracket arcs (thin, base colour), snap-rotating 45 deg; core arcs
            float ra = snapRot(t, 2.6, PI / 4.);
            add(col, segs(a + ra, 4., .60, r) * rr(r, R + 8. * MG, R + 10. * MG) * .8 * v2);
            add(col, segs(a - ra, 3., .62, r) * band(r - R * .30, 1.2) * .7 * v3);
            // cardinal chevrons pointing in
            float a4 = gmod(a + PI / 4., PI / 2.) - PI / 4.; float2 l = float2(r * cos(a4) - (R + 34. * MG), r * sin(a4));
            float ch = band(l.x - abs(l.y) * .9 + 6., 1.4) * (1. - smoothstep(9., 11., abs(l.y)));
            add(hot, ch * v3 * (.6 + .4 * sin(t * 3.)));
            // centre mark
            add(hot, (1. - smoothstep(2.2, 3.6, r)) * v1);
            float2 f = float2(min(abs(q.x), abs(q.y)), max(abs(q.x), abs(q.y)));
            add(col, band(f.x, .8) * rr(f.y, 9., 20.) * .9 * v2);
            // pulse travelling to the rim
            float pr = frac(t / 1.9); add(col, band(r - R * easeOut(pr), 1.) * (1. - pr) * inside * .55 * v3);
            // orbiting sparks (all within 10*MG of the rim; their glow is under 1e-8 140 px beyond); own marks only (a threat's
            // edge is the hazard boundary, and nine threats on screen are the pass's worst frame)
            if (THR < .5 && abs(r - R) < 10. * abs(MG) + 140.) for (int i = 0; i < 6; i++)
            {
                float fi = float(i); float an = fi * 1.0472 + t * (.35 + .07 * fi);
                float rad = R + (4. + 6. * sin(t * 1.3 + fi * 2.1)) * MG; float2 sp = float2(cos(an), sin(an)) * rad;
                float d = length(q - sp); add(hot, exp(-d * d / 10.) * v3);
                add(col, exp(-length(q - float2(cos(an - .09), sin(an - .09)) * rad) / 7.) * .35 * v3);
            }
        }
        if (charge >= 0.)
        {
            float cu = charge;
            float fill = inside * (1. - smoothstep(cu * R - AA, cu * R + AA, r));
            float st = fill > 0. ? fbm(float2(a * 14., u * 2. - t * 1.4)) : 0.;
            add(col, fill * (.05 + .06 * st) * FILL);
            add(hot, band(r - cu * R, 2.) * inside * 1.2);
            add(col, exp(-max(cu * R - r, 0.) / 16.) * fill * .55 * FILL);
            add(hot, band(r - Rv, 2.5) * rimDash * smoothstep(.75, 1., cu) * (.5 + .5 * sin(t * 26.)));
        }
        SH += inside * .26 * v1 + exp(-max(r - R, 0.) / 26.) * (1. - inside) * .20 * v1;
    }

    // ---------- Directional cone ----------
    void cone(float2 q, float R, float hw, float3 col, float3 hot, float t, float reveal, float charge)
    {
        float r = length(q), a = atan2(q.y, q.x), ang = abs(a), u = r / R;
        float v1 = easeOut(reveal * 2.2), v2 = easeOut(reveal * 2.2 - .5), v3 = easeOut(reveal * 2.2 - 1.);
        float Rv = R * lerp(.7, 1., v1);
        float dS = r * sin(clamp(ang - hw, -PI / 2., PI / 2.));
        float d = max(r - Rv, dS); float inside = 1. - smoothstep(-AA, AA, d);
        float nearO = smoothstep(26., 60., r);
        float rimDash = 1.;
        if (THR > .5) { if (nearHazard(d)) { rimDash = dashAt(r - Rv > dS ? a * r : r); hazardEdge(q, d, rimDash, col, hot, v1 * nearO); } }
        else { add(hot, band(d, 1.5) * nearO * v1); }
        add(col, exp(-abs(d) / 9.) * .36 * HALO * nearO * v1);
        if (inside > 0.)
        {
            float n = nearO > 0. ? fbm(float2(a * 9., r * .012 - t * .7) + 2.) : 0.;
            add(col, inside * exp(min(d, 0.) / 15.) * (.16 + .6 * n * n) * RIM * nearO * v2);
            float stre = vnoise(float2(a * 70., r * .016 - t * 1.5));
            add(col, inside * smoothstep(.72, .95, stre) * smoothstep(.15, .9, u) * .22 * v3);
        }
        float an = a / hw;
        float sg = step(abs(frac(an * 4.) - .5), .36);
        add(col, inside * band(r - Rv * .36, .8) * sg * .55 * v2);
        add(col, inside * band(r - Rv * .68, .8) * sg * .55 * v2);
        float cv = frac((r + abs(a) * R * .55) / (R * .16) - t * .55);
        float chev = smoothstep(.0, .06, cv) * (1. - smoothstep(.10, .16, cv));
        add(hot, inside * chev * (1. - smoothstep(hw * .20, hw * .26, ang)) * smoothstep(.12, .3, u) * (1. - smoothstep(.75, .95, u)) * .7 * v3);
        float sp = sin(t * 1.1) * .9; float swp = exp(-abs(an - sp) * 9.);
        add(col, inside * swp * smoothstep(.1, 1., u) * .18 * v3);
        float2 qq = float2(q.x, abs(q.y)); float2 cr = float2(cos(hw), sin(hw)) * Rv; float2 l = rot(qq - cr, hw);
        float br = max(band(l.x - 8. * MG, 1.3) * rr(l.y, -22. * MG, 8. * MG), band(l.y - 8. * MG, 1.3) * rr(l.x, -22. * MG, 8. * MG));
        add(hot, br * v2);
        add(hot, rr(r, Rv + 8. * MG, Rv + 11. * MG) * (1. - smoothstep(hw * .55, hw * .56, ang)) * v2);
        add(col, band(r - (Rv + 22. * MG), .7) * (1. - smoothstep(hw * .25, hw * .26, ang)) * .8 * v3);
        add(hot, band(r - 34., 1.3) * (1. - smoothstep(hw + .25, hw + .27, ang)) * v1);
        add(col, band(r - 44., .7) * segs(a, 24., .5, r) * (1. - smoothstep(hw + .5, hw + .52, ang)) * .7 * v2);
        if (charge >= 0.)
        {
            float cu = charge;
            float fill = inside * (1. - smoothstep(cu * R - AA, cu * R + AA, r)) * nearO;
            float st = fill > 0. ? fbm(float2(a * 30., u * 2. - t * 1.6)) : 0.;
            add(col, fill * (.05 + .06 * st) * FILL);
            add(hot, band(r - cu * R, 2.) * inside * 1.2);
            add(col, exp(-max(cu * R - r, 0.) / 18.) * fill * .5 * FILL);
            add(hot, band(d, 2.5) * rimDash * nearO * smoothstep(.75, 1., cu) * (.5 + .5 * sin(t * 26.)));
        }
        SH += inside * .24 * nearO * v1 + exp(-max(d, 0.) / 24.) * (1. - inside) * .16 * nearO * v1;
    }

    // ---------- Precision reticle ---------- (cyc: seconds since the lock appeared; the prototype loops it every 3.2 s)
    void reticle(float2 q, float R, float3 col, float3 hot, float t, float valid, float cyc)
    {
        float acq = easeOut(cyc / .45);
        if (valid < .5) { float gl = step(.9, vnoise(float2(floor(q.y / 9.), floor(t * 10.)))); q.x += gl * 5.; }
        float r = length(q), a = atan2(q.y, q.x);
        float Rb = R * lerp(1.7, 1., acq); float ro = (1. - acq) * PI / 2.;
        if (valid > .5)
        {
            add(hot, segs(a + ro + PI / 4., 4., .46, r) * rr(r, Rb - 2.4 * LW, Rb + 2.4 * LW));
            add(col, exp(-abs(r - Rb) / 9.) * .6 * HALO * segs(a + ro + PI / 4., 4., .5, r));
            add(col, segs(a, 48., .2, r) * rr(r, R * 1.32, R * 1.42) * .7 * acq);
            add(col, segs(a, 4., .06, r) * rr(r, R * 1.26, R * 1.5) * acq);
            add(col, band(r - R * 1.62, .7) * segs(a - t * .3, 3., .3, r) * .8 * acq);
            add(hot, segs(a - ro * 2., 2., .5, r) * band(r - R * .42, 1.5));
            float2 f = float2(min(abs(q.x), abs(q.y)), max(abs(q.x), abs(q.y)));
            // The core glow kept low (round 4: a white reticle on pale paving read as one blown-out blob; the brackets,
            // cross and dot carry it).
            add(hot, band(f.x, 1.3) * rr(f.y, R * .55, R * .86) * acq); add(col, exp(-r / (R * .9)) * .06);
            add(hot, 1. - smoothstep(2.4, 3.8, r));
            float pr = frac(t / 1.6); add(col, band(r - R * (1. + 1.1 * easeOut(pr)), 1.) * (1. - pr) * .6 * acq);
            float fl = exp(-cyc * 7.); add(hot, exp(-r * r / (R * R * .5)) * fl * .7);
            SH += (1. - smoothstep(R * .7, R * 1.9, r)) * .46;
        }
        else
        {
            float fk = .65 + .35 * step(.3, frac(t * 7.));
            add(hot, segs(a + PI / 4. + sin(t * 9.) * .03, 4., .30, r) * rr(r, R * 1.18 - 2.6 * LW, R * 1.18 + 2.6 * LW) * fk);
            add(col, segs(a, 20., .5, r) * band(r - R * 1.5, 1.2) * fk); add(col, exp(-abs(r - R * 1.18) / 9.) * .55 * HALO);
            float2 d = rot(q, PI / 4.); float2 f = float2(min(abs(d.x), abs(d.y)), max(abs(d.x), abs(d.y)));
            add(hot, band(f.x, 2.4) * rr(f.y, R * .12, R * .62) * fk); add(col, exp(-f.x / 7.) * rr(f.y, R * .1, R * .66) * .5);
            add(col, exp(-r / (R * .8)) * .30);
            float pr = frac(t / .9); add(col, band(r - R * (1.9 - .7 * pr), .9) * pr * .5);
            SH += (1. - smoothstep(R * .7, R * 1.9, r)) * .46;
        }
    }

    // ---------- Directional corridor ---------- (x from the caster along the aim; the near end starts 44 px out)
    void corridor(float2 q, float L, float W, float3 col, float3 hot, float t, float reveal, float charge)
    {
        float v1 = easeOut(reveal * 2.2), v2 = easeOut(reveal * 2.2 - .5), v3 = easeOut(reveal * 2.2 - 1.);
        float x = q.x, y = abs(q.y), S = 44., Lv = lerp(S + 40., L, v1);
        float d = max(max(S - x, x - Lv), y - W); float inside = 1. - smoothstep(-AA, AA, d); float u = x / L;
        float rimDash = 1.;
        if (THR > .5) { if (nearHazard(d)) { rimDash = dashAt(y - W > max(S - x, x - Lv) ? x : q.y); hazardEdge(q, d, rimDash, col, hot, v1); } }
        else { add(hot, band(d, 1.5) * v1); }
        add(col, exp(-abs(d) / 9.) * .36 * HALO * v1);
        if (inside > 0.)
        {
            float n = fbm(float2(q.y * .05, x * .012 - t * .7) + 2.);
            add(col, inside * exp(min(d, 0.) / 13.) * (.14 + .6 * n * n) * RIM * v2);
            float stre = vnoise(float2(q.y * .55, x * .016 - t * 1.5));
            add(col, inside * smoothstep(.72, .95, stre) * .20 * v3);
        }
        float tM = step(abs(frac(x / 180.) - .5), .012) * rr(y, W - 20., W - 3.);
        add(col, inside * (tM * .6) * v2);
        float sg = step(abs(frac(q.y / W * 1.5) - .5), .34);
        add(col, inside * (band(x - L * .36, .8) + band(x - L * .68, .8)) * sg * .5 * v2);
        float cv = frac((x + y * .9) / (L * .15) - t * .55);
        float chev = smoothstep(0., .06, cv) * (1. - smoothstep(.10, .16, cv));
        add(hot, inside * chev * (1. - smoothstep(W * .42, W * .5, y)) * smoothstep(.12, .25, u) * (1. - smoothstep(.8, .95, u)) * .7 * v3);
        float2 l = float2(x - Lv, y - W);
        add(hot, max(band(l.x - 8. * MG, 1.3) * rr(l.y, -22. * MG, 8. * MG), band(l.y - 8. * MG, 1.3) * rr(l.x, -22. * MG, 8. * MG)) * v2);
        float2 l0 = float2(S - x, y - W);
        add(hot, max(band(l0.x - 8. * MG, 1.3) * rr(l0.y, -16. * MG, 8. * MG), band(l0.y - 8. * MG, 1.3) * rr(l0.x, -16. * MG, 8. * MG)) * v2);
        add(hot, rr(x, Lv + 8. * MG, Lv + 11.5 * MG) * (1. - smoothstep(W * .55, W * .57, y)) * v2);
        add(col, band(x - (Lv + 22. * MG), .7) * (1. - smoothstep(W * .25, W * .27, y)) * .8 * v3);
        float sp = frac(t * .45); add(col, inside * exp(-abs(x - L * sp) / 14.) * (1. - sp) * .22 * v3);
        if (charge >= 0.)
        {
            float cx = S + (L - S) * charge;
            float fill = inside * (1. - smoothstep(cx - AA, cx + AA, x));
            float st = fill > 0. ? fbm(float2(q.y * .2, u * 3. - t * 1.6)) : 0.;
            add(col, fill * (.05 + .06 * st) * FILL); add(hot, band(x - cx, 2.) * inside * 1.2);
            add(col, exp(-max(cx - x, 0.) / 18.) * fill * .5 * FILL);
            add(hot, band(d, 2.5) * rimDash * smoothstep(.75, 1., charge) * (.5 + .5 * sin(t * 26.)));
        }
        SH += inside * .24 * v1 + exp(-max(d, 0.) / 24.) * (1. - inside) * .16 * v1;
    }

    // ---------- Range ring and tether ----------
    void rangeRing(float2 q, float R, float3 col)
    {
        float r = length(q), a = atan2(q.y, q.x);
        add(col, band(r - R, .8) * segs(a, 120., .55, r) * .55); add(col, segs(a, 12., .012, r) * rr(r, R - 9., R) * .6);
    }
    void tether(float2 q, float L, float gap0, float gap1, float3 col, float t)
    {
        add(col, band(q.y, .9) * step(frac(q.x / 22. - t * 1.2), .5) * rr(q.x, gap0, L - gap1) * .8);
    }

    // ---------- Shape-generic extras ----------
    float sdShape(float2 q)
    {
        if (gS == 0) { return length(q) - gR; }
        if (gS == 1) { float r = length(q); float an = abs(atan2(q.y, q.x)); return max(r - gR, r * sin(clamp(an - gHW, -PI / 2., PI / 2.))); }
        return max(max(44. - q.x, q.x - gL), abs(q.y) - gW);
    }
    float2 bPoint(float i)
    {
        float h = hash(float2(i, 7.3));
        if (gS == 0) { float a = h * 2. * PI; return gR * float2(cos(a), sin(a)); }
        if (gS == 1)
        {
            float a = (h * 2. - 1.) * gHW; if (hash(float2(i, 1.9)) < .5) { return gR * float2(cos(a), sin(a)); }
            return gR * (.15 + .85 * hash(float2(i, 4.4))) * float2(cos(gHW), sign(a) * sin(gHW));
        }
        float sd = hash(float2(i, 1.9)) < .5 ? -1. : 1.; return float2(lerp(44., gL, h), sd * gW);
    }
    // The projected light curtain rising from the boundary (16 sheets up to 72 px, squared fade, wispy scan noise) and 20
    // motes rising 46-96 px off the boundary. Heights in prototype screen px become world cm through upCm.
    // Bounds: the ray's ground point Pg lies |sd0| px from the outline (sdShape is 1-Lipschitz in px); at a height h px the ray
    // has moved Slope*h/VK px across the ground, so no sheet can be nearer than |sd0| minus that, and a mote on the outline
    // (5 px of sway) no nearer than that times |Dir.z| (a horizontal offset against the ray), times K (a point the scene does
    // not hide stands at most SD+5 along the ray).
    void volum(float3 col, float3 hot, float t, float amt, float curtain, float motes)
    {
        const float sd0 = abs(sdShape(local((Cam + Dir * TG).xy)));
        const float Slope = length(Dir.xy) / max(abs(Dir.z), 1e-4);
        float acc = 0.;
        if (curtain != 0. && sd0 - Slope * 72. / VK <= 1.3 * LW + AA + 1.)
        {
            for (int i = 1; i <= 16; i++)
            {
                float tt = (GZ + upCm(float(i) * 4.5) - Cam.z) / Dir.z;
                if (tt > 0. && tt < SD + 5.)
                {
                    float w = 1. - float(i) / 17.;
                    acc += band(sdShape(local((Cam + Dir * tt).xy)), 1.3) * w * w;
                }
            }
        }
        if (acc > 0.)
        {
            float scan = .35 + 1.1 * vnoise(float2(SPX.x * .07, SPX.y * .045 + t * 2.2)); float fl = .7 + .3 * vnoise(float2(SPX.x * .05, t * 3.));
            C += col * acc * .10 * amt * scan * fl * curtain;
        }
        if (motes <= 0.) { return; }
        // A mote's glow (hot exp(-d*d/4), col exp(-d/5)*.22) is under 1e-5 beyond 56 px.
        const float K = min(1., TG / max(SD + 5., 1.));
        if ((sd0 - Slope * 96. / VK - 5.) * abs(Dir.z) * K > 56.) { return; }
        for (int m = 0; m < 20; m++)
        {
            float fi = float(m); float sp = .22 + .3 * hash(float2(fi, 2.2)); float ph = t * sp + hash(float2(fi, 5.1));
            float p = frac(ph); float seed = fi + floor(ph) * 31.;
            float2 g = unlocal(bPoint(seed)) - float2(sin(p * 6. + fi) * 5. / PX, 0.);
            float3 M = float3(g, GZ + upCm(p * (46. + 50. * hash(float2(fi, 8.)))));
            float vis; float d = rayDist(M, vis); float k = (1. - p) * smoothstep(0., .1, p) * amt * vis * motes;
            C += hot * exp(-d * d / 4.) * k; C += col * exp(-d / 5.) * k * .22;
        }
    }
    // A thin beam rising from the mark's centre and a glowing orb with a pulsing ring hgt px above it.
    void marker(float hgt, float3 col, float3 hot, float t)
    {
        float3 B = float3(Ctr, GZ); float3 w0 = Cam - B; float b = Dir.z, dd = dot(Dir, w0), e = w0.z;
        float den = max(1. - b * b, 1e-4); float s = (b * e - dd) / den, u = (e - b * dd) / den;
        float ex = length(w0 + Dir * s - float3(0., 0., u)) * PX * (TG / max(s, 1.)); float h = u * PX * VK;
        float up = step(0., h) * step(h, hgt - 14.) * step(s, SD + 5.);
        C += col * exp(-ex / 1.4) * up * exp(-h / (hgt * .7)) * .8; C += col * exp(-ex / 7.) * up * exp(-h / (hgt * .5)) * .12;
        float vis; float dm = rayDist(B + float3(0., 0., upCm(hgt + 5. * sin(t * 3.))), vis);
        C += (hot * exp(-dm * dm / 14.) + col * exp(-dm / 9.) * .7 + col * band(dm - 13. - 2. * sin(t * 5.), .7) * .7) * vis;
    }
    // The thrown arc: 36 beads marching on a parabola from the hand (From) to the landing, apex H px.
    void traj(float3 From, float H, float3 col, float3 hot, float t)
    {
        float3 B = float3(Ctr, GZ);
        // Every bead lies in the vertical plane through the throw (normal Nn): a bead u cm along it from where the ray meets the
        // plane is at least u*|dot(Dir, Nn)|*PX*K px off the ray, and a bead's glow is under 1e-5 beyond 56 px, so only the beads
        // within Wd cm of that point along the throw are drawn.
        const float2 Ch = B.xy - From.xy; const float Lc = length(Ch);
        const float Ph = frac(t * 1.5);
        int i0 = 0, i1 = 35;
        if (Lc > 1.)
        {
            const float2 Cd = Ch / Lc; const float Dn = abs(dot(Dir.xy, float2(-Cd.y, Cd.x)));
            const float K = min(1., TG / max(SD + 5., 1.));
            if (Dn * K > .02)
            {
                const float Tp = dot(From.xy - Cam.xy, float2(-Cd.y, Cd.x)) / dot(Dir.xy, float2(-Cd.y, Cd.x));
                const float U0 = dot(Cam.xy + Dir.xy * Tp - From.xy, Cd);
                const float Wd = 56. / (PX * Dn * K);
                i0 = max(0, (int)ceil((U0 - Wd) / Lc * 36. - Ph));
                i1 = min(35, (int)floor((U0 + Wd) / Lc * 36. - Ph));
            }
        }
        [loop] for (int i = i0; i <= i1; i++)
        {
            float sv = (float(i) + Ph) / 36.;
            float3 P = lerp(From, B, sv) + float3(0., 0., upCm(4. * H * sv * (1. - sv)));
            float vis; float d = rayDist(P, vis);
            float w = smoothstep(0., .08, sv) * smoothstep(1., .92, sv) * vis; float big = step(.5, frac(float(i) * .25 + .1)) * .6 + .4;
            C += hot * exp(-d * d / (2. + 2. * big)) * w * .9; C += col * exp(-d / 4.5) * w * .22;
        }
    }
    // Own view: the living energy filament on the boundary, light spilling onto the ground, drifting wisps inside.
    void fringe(float2 q, float amt)
    {
        float d = sdShape(q); float inside = 1. - smoothstep(-AA, AA, d);
        float ph = (gS == 0 ? atan2(q.y, q.x) * gR : q.x + q.y); float tw = sin(ph * .085 + T * 2.6);
        add(gCol, (band(d - 3.4 * tw, .8) + band(d + 3.4 * tw, .8)) * .55 * amt);
        float bd = band(d, 1.1);
        if (bd > 0.) { add(gHot, bd * (.25 + .25 * vnoise(float2(ph * .06, T * 5.))) * amt); }
        // FXC (the D3D11 / SM5 cook) overflows its stack on the whole pass with this swirl in (fxc 10.0.26100 at /O1-/O3, the
        // cook's ShaderCompileWorker crashes): SM5 draws the fringe without its inner swirl; SM6 (DXC, the DX12 default) has it.
#if !COMPILER_FXC
        if (LITE < .5 && inside > 0.)
        {
            float w1 = fbm(q * .018 + float2(T * .25, -T * .18)); float w2 = fbm(q * .03 + w1 * 2.2 - T * .2);
            add(gCol, inside * smoothstep(.50, .78, w2) * exp(min(d, 0.) / 90.) * .20 * amt);
        }
#endif
        GL += gCol * (exp(-abs(d) / (d < 0. ? FIN : 40.)) * .42 + inside * .06 * FIN / 40.) * amt * (LITE > .5 ? .5 : 1.);
    }
    // Enemy view: the charged ground cracks and glows from inside (domain-warped two-scale Voronoi fissures).
    float2 h2(float2 p) { return frac(sin(float2(dot(p, float2(127.1, 311.7)), dot(p, float2(269.5, 183.3)))) * 43758.5453); }
    float voroEdge(float2 x)
    {
        float2 n = floor(x), f = frac(x); float2 mg = 0., mr = 0.; float best = 8.;
        for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++)
        {
            float2 g = float2(float(i), float(j)); float2 r = g + h2(n + g) - f; float d = dot(r, r);
            if (d < best) { best = d; mr = r; mg = g; }
        }
        best = 8.;
        for (int j2 = -2; j2 <= 2; j2++) for (int i2 = -2; i2 <= 2; i2++)
        {
            float2 g = mg + float2(float(i2), float(j2)); float2 r = g + h2(n + g) - f;
            if (dot(mr - r, mr - r) > 1e-5) { best = min(best, dot(.5 * (mr + r), normalize(r - mr))); }
        }
        return best;
    }
    // x: the fissure lines, y: the distance to the nearest big fissure (px), z: the scorched patch weight.
    float3 cracks(float2 q)
    {
        float2 wq = q + (float2(fbm(q * .02 + 1.), fbm(q * .02 + 7.)) - .5) * 46.;
        float e = voroEdge(wq / 52. + 3.) * 52.; float e2 = voroEdge(wq / 19. + 9.) * 19.;
        float patchM = smoothstep(.34, .62, fbm(q * .013 + 4.));
        float veins = (1. - smoothstep(.4, 1.5, e)) * (.35 + .65 * patchM) + (1. - smoothstep(.3, 1., e2)) * .45 * (1. - smoothstep(2., 12., e)) * patchM;
        return float3(veins, max(e, 0.), patchM);
    }
    float fillMask(float2 q, float ch)
    {
        float d = sdShape(q); float inside = 1. - smoothstep(-AA, AA, d);
        if (gS == 2) { float cx = 44. + (gL - 44.) * ch; return inside * (1. - smoothstep(cx - 10., cx + 2., q.x)); }
        float r = length(q); return inside * (1. - smoothstep(ch * gR - 10., ch * gR + 2., r));
    }
    void threatFX(float2 q, float3 col, float3 hot, float t, float ch)
    {
        float d = sdShape(q); float inside = 1. - smoothstep(-AA, AA, d);
        float fm = fillMask(q, ch);
        // The cracks only inside the charge's fill.
        if (fm > 0. && FILL != 0.)
        {
            float3 k = cracks(q);
            float heat = .55 + .45 * vnoise(q * .045 + t * 1.4);
            add(hot, fm * k.x * heat * .8 * FILL); add(col, fm * exp(-k.y / 4.5) * .42 * heat * (.3 + .7 * k.z) * FILL);
        }
        SH += fm * .34; GL += col * (fm * .06 + exp(-abs(d) / 40.) * .30 * (.4 + ch));
        add(col, inside * exp(min(d, 0.) / 22.) * .22 * ch); add(hot, band(d + 6., .8) * .6 * ch);
    }
    // Release: a flash of at most two frames, the fissures flaring and dissolving in noise, a shock ring leaving the boundary.
    void release(float2 q, float3 col, float3 hot, float p, float t)
    {
        float d = sdShape(q); float inside = 1. - smoothstep(-AA, AA, d);
        float flash = 1. - smoothstep(0., .07, p);
        float k = (1. - p) * (1. - p); float o = easeOut(p) * 80. * MG;
        add(hot, inside * flash * .5);
        add(hot, band(d - o, 3. * (1. - p) + .6) * (1. - p) * 1.4); add(col, exp(-abs(d - o) / 16.) * (1. - p) * .7);
        // The dissolve's noise warped and turned off the pixel grid (a straight value noise cut at a sharp threshold read as
        // square blocks in the engine captures).
        float alive = 0.;
        if (inside > 0.)
        {
            float2 dq = rot(q, .62) * .028; dq += (float2(fbm(dq * 1.7 + 5.), fbm(dq * 1.7 + 9.)) - .5) * 1.4;
            float n = fbm(dq + 11.);
            float cut = .18 + p * .72;
            alive = smoothstep(cut - .06, cut + .06, n);
            float front = alive * (1. - smoothstep(cut + .02, cut + .12, n));
            float3 c = cracks(q);
            float flare = (1. + 1.4 * (1. - smoothstep(0., .25, p))) * (1. - p);
            // Only the fissure lines flare (their soft glow read as orange blotches once cut by the dissolve).
            add(hot, inside * c.x * alive * flare * .8 * FILL); add(col, inside * exp(-c.y / 3.) * .25 * alive * flare * FILL);
            add(col, inside * front * (1. - p) * .35);
        }
        add(hot, band(d, 1.5) * k); SH += inside * .26 * alive * (1. - p * .6);
        GL += col * exp(-abs(d - o) / 40.) * .25 * (1. - p);
    }
    // Far from an area, cone or corridor (FarPx beyond its outline, past every decoration, halo and spark: their light there
    // is under 1e-8) the ground layer is only the long tails: the underlay's (SH) and the ground light's (GL), the very
    // expressions of aoe/cone/corridor, threatFX and fringe with their inside, fill and bands at their exact zero.
    void farField(float2 q, int Shape, float R, float sd, float3 col, float reveal, float charge, float threat, float fringeAmt)
    {
        const float inside = 0.;
        float v1 = easeOut(reveal * 2.2);
        if (Shape == 0 && (LITE < .5 || threat > .5))
        {
            float r = length(q);
            SH += inside * .26 * v1 + exp(-max(r - R, 0.) / 26.) * (1. - inside) * .20 * v1;
        }
        else if (Shape == 1)
        {
            float r = length(q), ang = abs(atan2(q.y, q.x));
            float Rv = R * lerp(.7, 1., v1);
            float dS = r * sin(clamp(ang - gHW, -PI / 2., PI / 2.));
            float d = max(r - Rv, dS); float nearO = smoothstep(26., 60., r);
            SH += inside * .24 * nearO * v1 + exp(-max(d, 0.) / 24.) * (1. - inside) * .16 * nearO * v1;
        }
        else if (Shape == 3)
        {
            float x = q.x, y = abs(q.y), S = 44., Lv = lerp(S + 40., gL, v1);
            float d = max(max(S - x, x - Lv), y - gW);
            SH += inside * .24 * v1 + exp(-max(d, 0.) / 24.) * (1. - inside) * .16 * v1;
        }
        if (threat > .5)
        {
            float ch = max(charge, 0.); const float fm = 0.;
            GL += col * (fm * .06 + exp(-abs(sd) / 40.) * .30 * (.4 + ch));
        }
        if (fringeAmt > 0.) { GL += gCol * (exp(-abs(sd) / 40.) * .42 + inside * .06) * fringeAmt * (LITE > .5 ? .5 : 1.); }
    }
    // Countdown: 24 outer segments light clockwise.
    void countdown(float2 q, float R, float3 col, float3 hot, float ch)
    {
        float r = length(q), a = atan2(q.x, -q.y);
        float u = a / (2. * PI) + .5; float sg = segs(a, 24., .7, r) * rr(r, R + 16. * MG, R + 22. * MG);
        add(hot, sg * step(u, ch)); add(col, sg * .18);
    }
};

FLDAimTarget F;
F.LW = max(Tune.w, .05); F.HALO = Tune2.x; F.RIM = Tune2.y; F.FILL = Tune2.z; F.MG = Tune3.x; F.T = T;
const float PxPerCm = max(Tune.x, 1e-3);
const float t = T;
F.PX = PxPerCm;
F.Cam = Cam;
float3 V = WP - Cam;
F.SD = length(V);
F.Dir = V / max(F.SD, 1e-3);
F.SPX = UV * VS * (1920. / max(VS.x, 1.));
F.VK = clamp(sqrt(saturate(1. - F.Dir.z * F.Dir.z)), .2, 1.);
// The ray's footprint per pixel (gradients taken here, outside the mark loop's divergent flow).
const float3 DDx = ddx(F.Dir), DDy = ddy(F.Dir);
const int Count = (int)round(Tune3.w);
float3 TC = 0, TGL = 0; float TA = 0, TSH = 0;
// How pale the ground under the pixel is (display luminance): on pale sunlit paving a near-white mark's soft light (halo,
// fill, curtain, ground light) lifts every channel at once and reads as a milky disc, so for such a mark it gives way there
// to the crisp line and a deeper underlay. A coloured mark lifts mainly its own channels and keeps its light; on dark ground
// nothing changes.
const float PalePlate = smoothstep(.28, .62, dot(Plate.rgb, float3(.2126, .7152, .0722)));
[loop] for (int m = 0; m < Count; m++)
{
    // The columns the reach test needs first; the rest only for a mark near the pixel.
    const float4 S0 = Marks.Load(int3(0, m, 0)), S1 = Marks.Load(int3(1, m, 0)), S5 = Marks.Load(int3(5, m, 0)), S7 = Marks.Load(int3(7, m, 0));
    const int Shape = (int)round(S0.x);
    F.GZ = S5.w;
    if (abs(F.Dir.z) < 1e-4) { continue; }
    F.TG = (F.GZ - Cam.z) / F.Dir.z;
    if (F.TG <= 0.) { continue; }
    const float3 Pg = Cam + F.Dir * F.TG;
    F.Ctr = S1.xy; F.Head = S0.w; F.Turn = Shape == 1 || Shape == 3 || Shape == 5;
    const float R = S0.y * PxPerCm;
    F.gR = R; F.gHW = S0.z; F.gL = S1.z * PxPerCm; F.gW = S1.w * PxPerCm;
    F.gS = Shape == 1 ? 1 : (Shape == 3 ? 2 : 0);
    F.LITE = S7.x;
    const float Volum = S7.y, MarkerPx = S7.z, TrajPx = S7.w;
    // Skip pixels far from the mark (its ground reach, plus the height its depth layers stand to).
    const float Reach = (Shape == 3 ? sqrt(S1.z * S1.z + S1.w * S1.w) : (Shape == 5 ? S1.z : S0.y * (Shape == 2 ? 2.2 : 1.)))
        + (Shape == 4 || Shape == 5 ? 20. : 150.) / PxPerCm + ((Volum > 0. || MarkerPx > 0.) ? 260. : 0.);
    bool Near = length(Pg.xy - F.Ctr) < Reach;
    float4 S8 = 0;
    if (TrajPx > 0.)
    {
        S8 = Marks.Load(int3(8, m, 0));
        const float2 Ab = S1.xy - S8.xy; const float h = saturate(dot(Pg.xy - S8.xy, Ab) / max(dot(Ab, Ab), 1.));
        Near = Near || length(Pg.xy - S8.xy - Ab * h) < 260.;
    }
    if (!Near) { continue; }
    const float4 S2 = Marks.Load(int3(2, m, 0)), S3 = Marks.Load(int3(3, m, 0)), S4 = Marks.Load(int3(4, m, 0)), S6 = Marks.Load(int3(6, m, 0));
    F.cH = cos(F.Head); F.sH = sin(F.Head);
    const float3 dPx = F.TG * (DDx - F.Dir * (DDx.z / F.Dir.z)), dPy = F.TG * (DDy - F.Dir * (DDy.z / F.Dir.z));
    F.AA = clamp(1.1 * sqrt(.5 * (dot(dPx.xy, dPx.xy) + dot(dPy.xy, dPy.xy))) * PxPerCm, .3, 6.);
    F.C = 0; F.A = 0; F.SH = 0; F.GL = 0;
    const float3 Colour = S5.rgb, Hot = S6.rgb; F.gCol = Colour; F.gHot = Hot;
    const float Reveal = S2.x, Charge = S2.y, Valid = S2.z, Age = S2.w;
    const float Wipe = S3.x, Rel = S3.y, Fringe = S3.z, Threat = S3.w;
    F.THR = Threat;
    F.FIN = Shape == 2 ? 14. : 40.;
    // A threat is at full strength on its first frame (no reveal) with a brief pop: Age (S2.w) runs from its first frame.
    F.POP = Threat > .5 ? exp(-max(Age, 0.) * 16.) : 0.;
    // The ground layer only on ground: within 12 cm of the mark's ground plane (drawn where the ray meets the plane), or a
    // level floor (normal up) within 100 cm of it, a step or a kerb, drawn where the pixel lies as a decal would. Not on a
    // body, a wall or a roof.
    const float Rise = WP.z - F.GZ;
    const bool bPlane = abs(Rise) < 12.;
    const float OnGround = (bPlane || (abs(Rise) < 100. && Nrm.z > .92)) ? 1. : 0.;
    const float2 q = F.local(bPlane ? Pg.xy : WP.xy);
    // The ground layer is multiplied by OnGround: off the ground it is not drawn at all.
    const bool Far = OnGround > 0. && Rel < 0. && (Shape == 0 || Shape == 1 || Shape == 3) && F.sdShape(q) > 120. + 40. * abs(F.MG);
    if (OnGround <= 0.) {}
    else if (Far)
    {
        const bool LiteOwn = Shape == 0 && F.LITE > .5 && Threat < .5;
        F.farField(q, Shape, R, F.sdShape(q), Colour, Reveal, Charge, LiteOwn ? 0. : Threat, LiteOwn ? max(Fringe, .8) : Fringe);
    }
    else if (Rel >= 0.)
    {
        F.release(q, Colour, Hot, saturate(Rel), t);
    }
    else if (Shape == 0)
    {
        if (F.LITE > .5 && Threat < .5) { F.fringe(q, max(Fringe, .8)); }
        else
        {
            F.aoe(q, R, Colour, Hot, t, Reveal, Charge);
            if (Threat > .5) { float ch = max(Charge, 0.); F.threatFX(q, Colour, Hot, t, ch); if (F.LITE < .5) { F.countdown(q, R, Colour, Hot, ch); } }
            if (Fringe > 0.) { F.fringe(q, Fringe); }
            if (S4.x > .5)
            {
                float r = length(q);
                for (int i = 0; i < 3; i++) { float pr = frac(t / 2.1 + float(i) / 3.); F.add(Colour, F.band(r - R * pr, 1.2) * (1. - pr) * smoothstep(0., .15, pr) * .6); }
            }
        }
    }
    else if (Shape == 1)
    {
        F.cone(q, R, S0.z, Colour, Hot, t, Reveal, Charge);
        if (Threat > .5) { F.threatFX(q, Colour, Hot, t, max(Charge, 0.)); }
        if (Fringe > 0.) { F.fringe(q, Fringe); }
    }
    else if (Shape == 2)
    {
        F.reticle(q, R, Colour, Hot, t, Valid, Age);
        if (Threat > .5)
        {
            float r = length(q);
            F.hazardEdge(q, r - R * 1.5, F.segs(atan2(q.y, q.x), max(8., floor(2. * PI * R * 1.5 / 18.)), .6, r), Colour, Hot, 1.);
        }
        if (Wipe >= 0.)
        {
            float r = length(q), a = atan2(q.x, -q.y);
            float w = step(a / (2. * PI) + .5, Wipe);
            F.add(Hot, F.rr(r, R * 1.72, R * 1.72 + 5.) * w); F.add(Colour, exp(-abs(r - R * 1.74) / 8.) * .5 * w);
        }
        if (Fringe > 0.) { F.fringe(q, Fringe); }
    }
    else if (Shape == 3)
    {
        F.corridor(q, F.gL, F.gW, Colour, Hot, t, Reveal, Charge);
        if (Threat > .5) { F.threatFX(q, Colour, Hot, t, max(Charge, 0.)); }
        if (Fringe > 0.) { F.fringe(q, Fringe); }
    }
    else if (Shape == 4)
    {
        F.rangeRing(q, R, Colour);
    }
    else
    {
        F.tether(q, F.gL, S4.y, S4.z, Colour, t);
    }
    F.C *= OnGround; F.A *= OnGround; F.SH *= OnGround; F.GL *= OnGround;
    if (Rel < 0.)
    {
        if (Volum > 0.) { F.volum(Colour, Hot, t, Volum, Tune3.y, Tune3.z); }
        if (MarkerPx > 0.) { F.marker(MarkerPx, Colour, Hot, t); }
        if (TrajPx > 0.) { F.traj(S8.xyz, TrajPx, Colour, Hot, t); }
    }
    // A near-white mark (its colour's weakest channel near its strongest) on pale ground: soft light under the line's
    // strength fades, the ground light mostly goes, the underlay deepens (round 4 playtest: white marks were white fog).
    // A secondary (fanned) landing is drawn only by its soft filament: it keeps that and loses half its ground light.
    const float WhiteOnPale = PalePlate * smoothstep(.55, .9, min(min(Colour.r, Colour.g), Colour.b) / max(max(max(Colour.r, Colour.g), Colour.b), 1e-3));
    if (WhiteOnPale > 0.)
    {
        if (F.LITE > .5) { F.GL *= 1. - .5 * WhiteOnPale; }
        else
        {
            F.C *= lerp(1., smoothstep(.2, .9, max(max(F.C.r, F.C.g), F.C.b)), WhiteOnPale);
            F.GL *= 1. - .85 * WhiteOnPale;
            F.SH *= 1. + .9 * WhiteOnPale;
        }
    }
    const float Op = saturate(S6.w * Tune.y) * (1. + .3 * S4.w);
    TC = max(TC, F.C * Op); TGL = max(TGL, F.GL * Op); TA = max(TA, F.A * Op); TSH = max(TSH, F.SH * Op);
}
float3 O = Plate.rgb * (1. - saturate(TSH * Tune2.w) * .7) * (1. - saturate(TA) * .38) * (1. + max(TGL, 0.) * 1.15) + max(TC, 0.) * .9 * Tune.z;
return saturate(O);
