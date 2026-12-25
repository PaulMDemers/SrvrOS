export function price(units: number, rate: number): number {
  const quantity = Math.max(0, units)
  const gross = quantity * rate
  const rebate = quantity >= 10 ? gross / 5 : 0
  return gross - rebate
}
