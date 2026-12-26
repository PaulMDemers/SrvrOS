"""Conditional low-pulse bounds for a powered module on the external timebase."""
from pro112_binding import require


class PoweredReset:
    def __init__(self, envelope, limits, slew, minimum, error, timing):
        require(isinstance(envelope, (list, tuple)) and len(envelope) == 5 and
                all(type(v) is int for v in envelope) and slew and
                limits[0] < envelope[0] < envelope[1] and limits[1] < envelope[2] < envelope[3]
                and limits[2] < envelope[4], "need operating ranges, reset high, slew and pulse width")
        self.envelope, self.slew, self.minimum = envelope, slew, minimum
        self.error, self.timing, self.low = error, timing, limits[2]
        self.start = self.last = self.returned = None
        self.power_ok = True
        self.baseline_ok = True

    def pair(self, prior, now, previous, current, trigger, restart):
        # Every intermediate point is within half the interval of an endpoint.
        # Margin must cover both measurement error and the possible excursion.
        interval = now-prior+2*self.timing
        for i in (0, 1):
            low, high = self.envelope[2*i:2*i+2]
            margin = min(min(previous[i], current[i])-low, high-max(previous[i], current[i]))
            if 2000*(margin-self.error) < self.slew[i]*interval:
                self.power_ok = False
        high = 2000*(min(previous[2], current[2])-self.error-self.envelope[4]) >= self.slew[2]*interval
        low = 2000*(self.low-self.error-max(abs(previous[2]), abs(current[2]))) >= self.slew[2]*interval
        # Include the first asserted trigger sample. A line already
        # low at that sample could have fallen before the action.
        if trigger is None or trigger[1] == now+self.timing:
            self.baseline_ok &= high
        elif restart is None:
            # Only the final uninterrupted bounded low before restart
            # counts. A rebound restarts the clock even within one sample.
            if not low or prior-self.timing <= trigger[1]:
                self.start = self.last = None
            else:
                if self.start is None:
                    self.start = prior
                self.last = now
        elif not high:
            self.returned = None
        elif self.returned is None:
            self.returned = prior

    def result(self, resumed):
        span = 0 if self.start is None else max(0, self.last-self.start-2*self.timing)
        recovered = self.returned is not None and self.returned+self.timing < resumed[0]
        return dict(envelope_uv=self.envelope, max_slew_uv_per_us=self.slew,
                    supplies_in_range_if_bounds_valid=self.power_ok,
                    initial_high_if_bounds_valid=self.baseline_ok,
                    high_before_progress_if_bounds_valid=recovered,
                    final_low_min_ns=span, required_low_ns=self.minimum,
                    meets_pulse_if_bounds_valid=bool(self.power_ok and self.baseline_ok and
                                                    recovered and span >= self.minimum),
                    full_reset_proven=False)
