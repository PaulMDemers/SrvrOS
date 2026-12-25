exports.shipping = function shipping(items) {
  const weight = items.reduce((kg, item) => kg + item.kg, 0)
  const postage = 5 + weight * 2
  return postage
}
