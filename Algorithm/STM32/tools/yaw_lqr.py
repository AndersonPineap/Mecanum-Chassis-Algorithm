"""Fit one DriverBoard yaw step-response trace. No firmware or calibration is written."""
import argparse
import cmath
import csv
import math
import struct


def read_trace(stream):
    rows = [row for row in csv.reader(stream) if row]
    # USART3 diagnostic log. Other lines have no control-sample timestamp.
    capture = [row for row in rows if row[0] == "Y"]
    if capture:
        return [(int(tick), int(command)/100, int(rate)/100)
                for _, tick, command, rate in capture]
    if not rows or rows[0] != ["tick_ms", "yaw_pct", "rate_dps"]:
        raise ValueError("expected Y records or CSV columns tick_ms,yaw_pct,rate_dps")
    return [(int(tick), float(command), float(rate)) for tick, command, rate in rows[1:]]


def identify(trace, jitter_ms):
    """Fit rate[k+1] = a rate[k] + b command[k] by least squares."""
    if len(trace) < 4 or not math.isfinite(jitter_ms) or jitter_ms < 0:
        raise ValueError("insufficient trace or invalid timing tolerance")
    for tick, u, rate in trace:
        if not (0 <= tick <= 0xffffffff and abs(u) <= 100 and abs(rate) <= 2000):
            raise ValueError("out-of-range tick, command or rate")
    pairs = list(zip(trace, trace[1:]))
    steps = [(q[0] - p[0]) & 0xffffffff for p, q in pairs]
    mean = sum(steps) / len(steps)
    if min(steps) < 20 or max(steps) >= 35 or max(abs(h - mean) for h in steps) > jitter_ms:
        raise ValueError("unexpected gaps or timing jitter in the control trace")
    rates = [p[2] for p, _ in pairs]
    commands = [p[1] for p, _ in pairs]
    following = [q[2] for _, q in pairs]

    def dot(v, w):
        return math.fsum(x * y for x, y in zip(v, w))

    rr, uu, ru = dot(rates, rates), dot(commands, commands), dot(rates, commands)
    rr1, ur1 = dot(rates, following), dot(commands, following)
    det = rr * uu - ru * ru
    if det <= 1e-9 * rr * uu:
        raise ValueError("insufficient independent command and rate variation")
    a, b = (uu * rr1 - ru * ur1) / det, (rr * ur1 - ru * rr1) / det
    if not (0 < a < 1 and b > 0):
        raise ValueError("expected decaying rate and positive clockwise response")
    residuals = [q[2] - a * p[2] - b * p[1] for p, q in pairs]
    return mean / 1000, a, b, math.sqrt(dot(residuals, residuals) / len(pairs))


def solve(dt, a, b, q_angle, q_rate, effort):
    """Discrete Riccati iteration for angle[k+1] = angle[k] + dt rate[k+1]."""
    if not all(math.isfinite(x) and x > 0 for x in (dt, a, b, q_angle, q_rate, effort)):
        raise ValueError("positive finite model and control weights required")
    # State = [angle error (degrees), yaw rate (degrees/s)], u = -K state.
    # A = [[1, d], [0, a]], B = [h, b]^T. Store only the symmetric entries of P.
    d, h = dt * a, dt * b
    p, s, t = q_angle, 0.0, q_rate
    for _ in range(100000):
        v, w = p * h + s * b, s * h + t * b
        denominator = effort + h * v + b * w
        k0, k1 = v / denominator, (d * v + a * w) / denominator
        pn = q_angle + p - v * k0
        sn = d * p + a * s - v * k1
        tn = q_rate + d * d * p + 2 * a * d * s + a * a * t - denominator * k1 * k1
        if not all(math.isfinite(x) for x in (pn, sn, tn)):
            raise ValueError("nonfinite Riccati solution")
        if all(math.isclose(x, y, rel_tol=1e-11) for x, y in ((p, pn), (s, sn), (t, tn))):
            break
        p, s, t = pn, sn, tn
    else:
        raise ValueError("Riccati iteration did not converge")
    # Check the same binary32 gains used on the MCU.
    k0, k1 = struct.unpack("<ff", struct.pack("<ff", k0, k1))
    trace, det = 1 - h * k0 + a - b * k1, a - b * k1
    root = cmath.sqrt(trace * trace - 4 * det)
    poles = (trace + root) / 2, (trace - root) / 2
    if not (k0 > 0 and k1 > 0 and all(abs(z) < 1 for z in poles)):
        raise ValueError("gains incompatible with firmware or unstable discrete poles")
    return k0, k1, poles


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("csv")
    parser.add_argument("--q-angle", required=True, type=float)
    parser.add_argument("--q-rate", required=True, type=float)
    parser.add_argument("--effort", required=True, type=float, help="scalar control penalty R")
    parser.add_argument("--jitter-ms", type=float, default=1)
    args = parser.parse_args()
    try:
        with open(args.csv, encoding="utf-8-sig", newline="") as stream:
            samples = read_trace(stream)
        dt, a, b, rmse = identify(samples, args.jitter_ms)
        k0, k1, poles = solve(dt, a, b, args.q_angle, args.q_rate, args.effort)
    except (ValueError, OSError, TypeError, ArithmeticError, csv.Error) as exc:
        parser.error(str(exc))
    print(f"samples={len(samples)}, dt={dt:.8f}s, rate RMSE={rmse:.6g} deg/s")
    print(f"A=[[1, {dt*a:.9g}], [0, {a:.9g}]], B=[[{dt*b:.9g}], [{b:.9g}]]")
    print(f"candidate K=[{k0:.9g}, {k1:.9g}], poles={poles}")
    print("Linear fit only. Check residuals, loads, delay, slew and saturation before use.")


if __name__ == "__main__":
    main()
