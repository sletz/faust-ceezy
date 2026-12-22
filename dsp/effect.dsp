// The output stage of Ceezy, once on the sum of the voices (main() of
// reference/ceezy/patch/Ceezy.cmajor): a DC blocker, then the volume.
// Inputs: the three outputs of a voice (dsp/ceezy.dsp), summed by the host;
// the two flags are discarded. Outputs: the same signal on two channels.

declare name "effect";
declare license "ISC";

import("stdfaust.lib");

if(c, t, e) = select2(c, e, t);

// Volume, ramped over 256 frames as the endpoint's rampFrames annotation asks;
// the first frame takes the value as it is.
volume = hslider("Volume", 0.8, 0, 1, 0.001) : ramp(256);

ramp(n, x) = loop ~ (_, _, _) : (_, !, !)
with {
    loop(c, st, left) = c2, st1, left2
    with {
        first = 1 - 1';
        changes = (x != x') & (first == 0);
        c0 = if(first, x, c);
        st1 = if(changes, (x - c0) / n, st);
        left1 = if(changes, n, left);
        c2 = if(left1 > 0, if(left1 == 1, x, c0 + st1), c0);
        left2 = max(0, left1 - 1);
    };
};

// "The windows of the resonant waves leave the signal off center":
// dcOut = sum - dcIn + 0.995 dcOut, then gain = volume^2 0.16.
dcblock = _ <: _, mem : - : + ~ *(0.995);

output(mix, active, damped) = dcblock(mix) * (volume * volume * 0.16) <: _, _;

process = output;
