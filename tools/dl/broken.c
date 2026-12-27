extern int deliberately_missing(void);
extern int price_cents(int, int, int);
int broken(void) { return price_cents(1, 1, 0) + deliberately_missing(); }
