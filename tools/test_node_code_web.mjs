// Run after building the guest bundle with tools/node_code_web.py.
import assert from 'node:assert/strict'
import { test } from 'node:test'
import service from '../build/node-linux/code-web/web.cjs'

function request (language, text, action = 'diagnostic', name = 'page.' + language) {
  const [before, after] = text.split('|')
  const lines = before.split('\n')
  const position = after === undefined ? undefined : { line: lines.length - 1, character: lines.at(-1).length }
  return service.webRequest({ uri: 'file:///src/' + name, version: 1, language, text: before + (after ?? '') }, action, position)
}

test('HTML reports broken tags, completes a tag and documents elements', async () => {
  assert.equal((await request('html', '<section>'))[0].range.start.character, 0)
  assert.deepEqual(await request('html', '<!doctype html><html><body><br></body></html>'), [])
  const { items } = await request('html', '<sect|', 'completion')
  assert.equal(items[0].replacement, 'section')
  assert.match((await request('html', '<tit|le></title>', 'hover')).contents, /title/)
})

test('CSS preserves the property and value position in snippet completions', async () => {
  const { items } = await request('css', 'a { col|', 'completion')
  assert.equal(items[0].replacement, 'color: ;')
  assert.equal(items[0].cursor, 7)
  assert.equal((await request('css', '.x { unknown-attr: 0 }'))[0].code, 'unknownProperties')
})

test('strict JSON, JSONC and package.json use distinct validation rules', async () => {
  const commented = '{ // comment\n "key": 1, }'
  assert.ok((await request('json', commented)).length)
  assert.deepEqual(await request('jsonc', commented), [])
  assert.deepEqual(await request('json', '{"private":1}'), [])
  assert.match((await request('json', '{"private":1}', 'diagnostic', 'package.json'))[0].message, /boolean/)
  const { items } = await request('json', '{"na|', 'completion', 'package.json')
  assert.equal(items[0].start, 1)
  assert.equal(items[0].replacement, '"name": ""')
  assert.equal(items[0].cursor, 9)
})

test('Vue exposes script setup bindings in the template and maps style ranges to the component', async () => {
  const start = '<script setup lang="ts">const count: number = 3</script>\r\n<template>'
  const end = '</template>\r\n<style scoped>p { bad-rule: 2 }</style>'
  const issues = await request('vue', start + '😀 {{ count }}' + end)
  assert.equal(issues.length, 1)
  assert.deepEqual(issues[0].range.start, { line: 2, character: 18 })
  assert.match((await request('vue', start + '{{ co|unt }}' + end, 'hover')).contents, /Vue count/)
  assert.equal((await request('vue', start + '{{ cou| }}' + end, 'completion')).items[0].label, 'count')
  assert.ok((await request('vue', '<template><p></template>')).length)
  assert.ok((await request('vue', '<script setup>const = 1</script>')).length)
})
