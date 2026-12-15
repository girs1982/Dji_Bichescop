int tx_duration_ok(long seconds) {
    return seconds >= 0 && seconds <= 9999999;
}
int tx_timed_out(long seconds, double elapsed) {
    return seconds > 0 && elapsed >= (double)seconds;
}
