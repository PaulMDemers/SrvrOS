/* No DT_NEEDED. Only a globally visible provider can satisfy this import. */
extern int price_cents(int, int, int);
int cost(void) { return price_cents(4, 3, 25); }
