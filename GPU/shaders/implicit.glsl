uint position(uint row) {
    uint l = 0, r = m;
    while (l + 1 < r) {
        uint mid = (l + r) / 2;
        if (groups[3 * mid] <= row)
            l = mid;
        else
            r = mid;
    }
    return groups[3 * l + 1] - (row - groups[3 * l]) * h;
}
