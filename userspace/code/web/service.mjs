// Keep all ranges in the original document, including the style blocks
// of a Vue component. Masking preserves CRLFs and UTF-16 positions.
import { TextDocument } from 'vscode-languageserver-textdocument'
import { getLanguageService as htmlService } from 'vscode-html-languageservice'
import { getCSSLanguageService } from 'vscode-css-languageservice'
import { getLanguageService as jsonService } from 'vscode-json-languageservice'
import { parse as component, compileScript } from '@vue/compiler-sfc'
import { parse as template } from '@vue/compiler-dom'

const html = htmlService()
const css = getCSSLanguageService()
const json = jsonService({})
const manifest = {
  name: 'Package name', version: 'Package version', private: 'Prevent publishing this package',
  type: 'JavaScript module format', scripts: 'Commands available through npm run',
  dependencies: 'Packages needed at runtime', devDependencies: 'Packages needed for development',
  description: 'Short package description', workspaces: 'Local workspace package paths',
  main: 'Default package entry point', license: 'Package license', engines: 'Supported engine versions'
}
json.configure({ validate: true, schemas: [{
  uri: 'srvros://schemas/package.json', fileMatch: ['package.json'],
  schema: { type: 'object', properties: Object.fromEntries(Object.entries(manifest).map(([key, description]) => [
    key, { description, type: key === 'private' ? 'boolean' : key === 'workspaces' ? ['array', 'object']
      : ['dependencies', 'devDependencies', 'scripts', 'engines'].includes(key) ? 'object' : 'string' }
  ])) }
}] })

function mask (text, block) {
  const blank = s => s.replace(/[^\r\n]/g, ' ')
  return blank(text.slice(0, block.loc.start.offset)) + block.content + blank(text.slice(block.loc.end.offset))
}

function issue (document, error, offset = 0) {
  const start = offset + (error.loc?.start?.offset ?? error.pos ?? 0)
  const end = Math.max(start + 1, offset + (error.loc?.end?.offset ?? 0))
  return { message: error.message || String(error), severity: 1,
    range: { start: document.positionAt(start), end: document.positionAt(end) } }
}

function inspectVue (document, position) {
  const text = document.getText()
  const { descriptor, errors } = component(text, { filename: document.uri, sourceMap: false })
  const issues = errors.map(e => issue(document, e))
  const { script, scriptSetup, styles, template: markup } = descriptor
  let bindings = {}
  if ((scriptSetup || script) && !errors.length) {
    try {
      bindings = compileScript(descriptor, { id: 'editor', sourceMap: false }).bindings ?? {}
    } catch (e) {
      const block = [scriptSetup, script].find(b => b && e.message.includes(b.content.trim())) ?? scriptSetup ?? script
      issues.push(issue(document, e, block.loc.start.offset))
    }
  }
  const at = position && document.offsetAt(position)
  const contains = block => block && at >= block.loc.start.offset && at <= block.loc.end.offset
  for (const style of styles) {
    if (style.lang && style.lang !== 'css') continue
    const embedded = TextDocument.create(document.uri, 'css', document.version, mask(text, style))
    const sheet = css.parseStylesheet(embedded)
    if (!position) issues.push(...css.doValidation(embedded, sheet))
    if (contains(style)) return { service: css, document: embedded, parsed: sheet }
  }
  if (!position) return { issues }
  const inScript = contains(scriptSetup) || contains(script)
  const inTemplate = contains(markup)
  if (inTemplate) {
    document = TextDocument.create(document.uri, 'html', document.version, mask(text, markup))
  }
  return { document, service: html, parsed: html.parseHTMLDocument(document), bindings, inScript, inTemplate }
}

// Resolve the simple numbered tab stops emitted by the language services.
// Leave the caret at the first editable field, falling back to the final stop.
function insertion (edit, item) {
  if (!edit) return { replacement: item.label }
  if (item.insertTextFormat !== 2) return { replacement: edit.newText }
  let replacement = ''
  let last = 0
  let cursor
  let rank = Infinity
  for (const match of edit.newText.matchAll(/\\([$}\\])|\$(\d+)|\$\{(\d+)(?::([^}]*))?\}/g)) {
    replacement += edit.newText.slice(last, match.index)
    last = match.index + match[0].length
    if (match[1]) { replacement += match[1]; continue }
    const index = Number(match[2] ?? match[3]) || Number.MAX_SAFE_INTEGER
    if (index < rank) {
      rank = index
      cursor = replacement.length
    }
    replacement += match[4] ?? ''
  }
  return { replacement: replacement + edit.newText.slice(last), cursor }
}

export async function webRequest (doc, action, position) {
  const { uri, language, version, text } = doc
  const source = TextDocument.create(uri, language, version, text)
  const check = action === 'diagnostic'
  let context
  if (language === 'vue') {
    context = inspectVue(source, position)
    if (check) return context.issues
  } else if (language === 'html') {
    if (check) {
      const issues = []
      template(text, { delimiters: ['\u0000', '\u0000'], onError: e => issues.push(issue(source, e)) })
      return issues
    }
    context = { service: html, document: source, parsed: html.parseHTMLDocument(source) }
  } else if (language === 'css') {
    context = { service: css, document: source, parsed: css.parseStylesheet(source) }
    if (check) return css.doValidation(source, context.parsed)
  } else {
    context = { service: json, document: source, parsed: json.parseJSONDocument(source) }
    if (check) return json.doValidation(source, context.parsed,
      { comments: language === 'jsonc' ? 'ignore' : 'error', trailingCommas: language === 'jsonc' ? 'ignore' : 'error' })
  }
  const { document, parsed, service, bindings, inScript, inTemplate } = context
  const at = source.offsetAt(position)
  const prefix = /[\w$-]*$/.exec(text.slice(0, at))[0]
  if (action === 'hover') {
    const word = prefix + /^[\w$-]*/.exec(text.slice(at))[0]
    if ((inTemplate || inScript) && Object.hasOwn(bindings, word)) {
      return { contents: 'Vue ' + word + ' (' + bindings[word] + ')' }
    }
    if (inScript) return
    const result = await service.doHover(document, position, parsed)
    const content = result?.contents
    return { contents: Array.isArray(content) ? content.map(c => c.value ?? c).join(' ') : content?.value ?? content }
  }
  const extras = inScript || inTemplate ? Object.keys(bindings).filter(k => !k.startsWith('__')) : []
  if (inTemplate) extras.push('v-if', 'v-else', 'v-for', 'v-model', 'v-bind', 'v-on', 'v-show', 'v-slot')
  const items = inScript ? [] : (await service.doComplete(document, position, parsed))?.items ?? []
  const unique = new Map()
  for (const item of [...extras.map(label => ({ label })), ...items]) {
    if (!item.label.toLowerCase().startsWith(prefix.toLowerCase()) || unique.has(item.label)) continue
    const edit = item.textEdit
    const range = edit?.range
    const start = range ? document.offsetAt(range.start) : at - prefix.length
    const end = range ? document.offsetAt(range.end) : at
    unique.set(item.label, { label: item.label, start, end, ...insertion(edit, item) })
    if (unique.size === 6) break
  }
  return { items: [...unique.values()] }
}
