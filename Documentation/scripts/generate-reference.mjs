// Generates the API reference pages from reference.json, which the engine writes with --export-reference.
// Usage: node scripts/generate-reference.mjs [path to reference.json]
// The path can also come from DOCS_REFERENCE_JSON; the default is .reference/reference.json next to package.json.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const SUPPORTED_FORMAT = 1;
const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const input = path.resolve(root, process.argv[2] ?? process.env.DOCS_REFERENCE_JSON ?? '.reference/reference.json');
const output = path.join(root, 'src/content/docs/reference/api');

/// Categories and classes of tests, debugging and the editor itself are not part of the game API.
const INTERNAL_CATEGORIES = new Set(['Tests', 'Debug', 'Editor', 'UI/Editor']);
const INTERNAL_NAME = /Test|^Editor|Debug/;

fs.rmSync(output, { recursive: true, force: true });
fs.mkdirSync(output, { recursive: true });

if (!fs.existsSync(input)) {
	writePage('index.md', {
		title: 'API reference',
		description: 'Reference of components, classes, enums and the scripting API generated from the engine.',
		order: 1,
	}, [
		'The reference is generated from the engine during the documentation build.',
		'',
		`This build had no \`reference.json\`. Export it with \`SREngine --export-reference ${path.relative(root, input).replaceAll('\\', '/')}\` and build the documentation again.`,
	]);
	console.log(`generate-reference: ${input} not found, wrote a placeholder page.`);
	process.exit(0);
}

const reference = JSON.parse(fs.readFileSync(input, 'utf8'));
if (reference.format !== SUPPORTED_FORMAT) {
	console.error(`generate-reference: format ${reference.format} is not supported, expected ${SUPPORTED_FORMAT}.`);
	process.exit(1);
}

const classes = new Map(reference.classes.map((item) => [item.name, item]));
const scriptTypes = parseAngelScript(reference.angelscript ?? '');

const isInternal = (item) => INTERNAL_CATEGORIES.has(item.category.join('/')) || INTERNAL_NAME.test(item.name);
const isDocumented = (item) => !item.hidden && !item.editorOnly && !isInternal(item);
const hasContent = (item) => visibleProperties(item).length > 0 || item.methods.length > 0 || scriptTypes.has(item.name);

const components = reference.classes.filter((item) => item.component && !item.abstract && isDocumented(item));
const otherClasses = reference.classes.filter((item) => !item.component && isDocumented(item) && hasContent(item));
const pageOf = new Map();
for (const item of components) {
	pageOf.set(item.name, `components/${slug(item.name)}/`);
}
for (const item of otherClasses) {
	pageOf.set(item.name, `classes/${slug(item.name)}/`);
}
const scriptOnlyTypes = [...scriptTypes.values()].filter((type) => !classes.has(type.name) && type.kind !== 'enum');
for (const type of scriptOnlyTypes) {
	pageOf.set(type.name, `scripting/${slug(type.name)}/`);
}

for (const item of components) {
	writeClassPage(`components/${slug(item.name)}.md`, item, 'component');
}
for (const item of otherClasses) {
	writeClassPage(`classes/${slug(item.name)}.md`, item, 'class');
}
for (const type of scriptOnlyTypes) {
	writeScriptTypePage(`scripting/${slug(type.name)}.md`, type);
}
writeGlobalsPage();
writeEnumsPage();
writeIndexPage();

console.log(`generate-reference: ${components.length} components, ${otherClasses.length} classes, ${scriptOnlyTypes.length} script types, ${reference.enums.length} enums from engine ${reference.engineVersion}.`);

function writeIndexPage() {
	const byCategory = new Map();
	for (const item of components) {
		const category = item.category.join(' / ') || 'Other';
		if (!byCategory.has(category)) {
			byCategory.set(category, []);
		}
		byCategory.get(category).push(item);
	}

	const lines = [
		`Generated from SpaRcle Engine ${reference.engineVersion}: every component, class and enum the engine reflects, and the scripting API as AngelScript sees it.`,
		'Field names and descriptions are the ones the Inspector shows.',
		'',
		'- [Enums](enums/)',
		'- [Global script functions](scripting/globals/)',
		'',
		'## Components',
		'',
	];
	for (const [category, items] of [...byCategory.entries()].sort(([a], [b]) => a.localeCompare(b))) {
		lines.push(`### ${category}`, '');
		for (const item of sortByDisplayName(items)) {
			lines.push(`- [${escapeText(item.displayName)}](${pageOf.get(item.name)})`);
		}
		lines.push('');
	}

	lines.push('## Other classes', '');
	for (const item of sortByDisplayName(otherClasses)) {
		lines.push(`- [${escapeText(item.displayName)}](${pageOf.get(item.name)})`);
	}

	lines.push('', '## Script-only types', '');
	for (const type of scriptOnlyTypes.sort((a, b) => a.name.localeCompare(b.name))) {
		lines.push(`- [${escapeText(type.fullName)}](${pageOf.get(type.name)})`);
	}

	writePage('index.md', {
		title: 'API reference',
		description: 'Reference of components, classes, enums and the scripting API generated from the engine.',
		order: 1,
	}, lines);
}

function writeClassPage(file, item, kind) {
	const lines = [];
	const facts = [`**Class:** \`${item.name}\``];
	if (item.category.length > 0) {
		facts.push(`**Category:** ${item.category.join(' / ')}`);
	}
	if (item.bases.length > 0) {
		facts.push(`**Inherits:** ${item.bases.map(linkType).join(', ')}`);
	}
	if (item.singleton) {
		facts.push(`**Singleton:** \`${item.name}::Instance()\` in scripts`);
	}
	if (item.extensions.length > 0) {
		facts.push(`**Files:** ${item.extensions.map((extension) => `\`.${extension}\``).join(', ')}`);
	}
	lines.push(facts.join(' · '), '');

	const properties = visibleProperties(item);
	if (properties.length > 0) {
		lines.push('## Properties', '');
		lines.push(...propertiesTable(properties));
	}

	for (const base of baseChain(item)) {
		const inherited = visibleProperties(base);
		if (inherited.length > 0) {
			lines.push(`## Inherited from ${base.displayName}`, '');
			lines.push(...propertiesTable(inherited));
		}
	}

	const buttons = item.methods.filter((method) => method.editorButton);
	if (buttons.length > 0) {
		lines.push('## Inspector buttons', '');
		for (const method of buttons) {
			lines.push(`- **${escapeText(method.displayName)}**`);
		}
		lines.push('');
	}

	const methods = item.methods.filter((method) => !method.editorButton);
	if (methods.length > 0) {
		lines.push('## Methods', '', 'Callable from scripts and as Flux nodes.', '');
		lines.push('| Method | Returns |', '|---|---|');
		for (const method of methods) {
			const params = method.params.map((param) => `${param.output ? 'out ' : ''}${param.type} ${param.name}`).join(', ');
			lines.push(`| \`${escapeCode(`${method.name}(${params})${method.const ? ' const' : ''}`)}\` | ${typeCell(method.returns)} |`);
		}
		lines.push('');
	}

	const scriptType = scriptTypes.get(item.name);
	if (scriptType) {
		lines.push('## Scripting API', '', '```angelscript', scriptType.declaration, '```', '');
	}

	writePage(file, {
		title: item.displayName,
		description: kind === 'component'
			? `The ${item.displayName} component${item.category.length ? ` (${item.category.join(' / ')})` : ''}: properties, methods and scripting API.`
			: `The ${item.displayName} class: properties, methods and scripting API.`,
	}, lines);
}

function writeScriptTypePage(file, type) {
	writePage(file, {
		title: type.fullName,
		description: `The ${type.fullName} script type: its AngelScript declaration.`,
	}, [
		`A type available to AngelScript${type.namespace ? ` in the \`${type.namespace}\` namespace` : ''}.`,
		'',
		'```angelscript',
		type.declaration,
		'```',
	]);
}

function writeGlobalsPage() {
	const globals = scriptTypes.globals;
	writePage('scripting/globals.md', {
		title: 'Global script functions',
		description: 'Free functions, funcdefs and global properties of the scripting API.',
		order: 1,
	}, [
		'Functions and properties outside classes, grouped by namespace.',
		'',
		'```angelscript',
		globals.join('\n'),
		'```',
	]);
}

function writeEnumsPage() {
	const lines = ['Every enum the engine reflects. Flag enums combine values with `|`.', ''];
	for (const item of reference.enums) {
		lines.push(`## ${item.name}`, '');
		if (item.flags) {
			lines.push('Flags.', '');
		}
		lines.push('| Value | Number |', '|---|---|');
		for (const value of item.values) {
			lines.push(`| \`${escapeCode(value.name)}\` | ${value.value ?? ''} |`);
		}
		lines.push('');
	}
	writePage('enums.md', {
		title: 'Enums',
		description: 'All enums of the engine with their values.',
		order: 2,
	}, lines);
}

function propertiesTable(properties) {
	const lines = ['| Inspector | Script name | Type | Default | Description |', '|---|---|---|---|---|'];
	for (const property of properties) {
		const notes = [];
		if (property.readOnly) {
			notes.push('Read-only.');
		}
		if (property.tags.some((tag) => tag.name === 'replicated')) {
			notes.push('Replicated.');
		}
		const description = [escapeText(property.tooltip), ...notes].filter(Boolean).join(' ');
		const name = scriptName(property);
		lines.push(`| **${escapeText(property.displayName)}** | ${name ? `\`${escapeCode(name)}\`` : ''} | ${typeCell(property.type)} | ${formatDefault(property.default)} | ${description} |`);
	}
	lines.push('');
	return lines;
}

function visibleProperties(item) {
	return item.properties.filter((property) => !property.hidden && !property.private && !property.debugOnly);
}

function baseChain(item) {
	const chain = [];
	const visit = (current) => {
		for (const baseName of current.bases) {
			const base = classes.get(baseName);
			if (base && !chain.includes(base)) {
				chain.push(base);
				visit(base);
			}
		}
	};
	visit(item);
	return chain;
}

function linkType(name) {
	const page = pageOf.get(name);
	return page ? `[${escapeText(classes.get(name)?.displayName ?? name)}](../../${page})` : `\`${escapeCode(name)}\``;
}

function typeCell(type) {
	const page = pageOf.get(type);
	return page ? `[\`${escapeCode(type)}\`](../../${page})` : `\`${escapeCode(type)}\``;
}

/// Serialized values keep the type as the key: {"float": 1}, {"fields": {"x": ...}}.
function formatDefault(value) {
	if (value === null || value === undefined) {
		return '';
	}
	const text = formatValue(value);
	return text === '' ? '' : `\`${escapeCode(text)}\``;
}

function formatValue(value) {
	if (value === null || value === undefined) {
		return '';
	}
	if (typeof value !== 'object') {
		return typeof value === 'string' ? `"${value}"` : String(value);
	}
	if (Array.isArray(value)) {
		return `[${value.map(formatValue).join(', ')}]`;
	}
	if (value.fields && typeof value.fields === 'object') {
		return `(${Object.values(value.fields).map(formatValue).join(', ')})`;
	}
	const keys = Object.keys(value);
	if (keys.length === 1) {
		const inner = value[keys[0]];
		if (typeof inner === 'number') {
			return Number.isInteger(inner) || !String(inner).includes('e') ? String(inner) : inner.toPrecision(6);
		}
		return typeof inner === 'object' ? formatValue(inner) : String(inner);
	}
	return JSON.stringify(value);
}

/// Splits as.predefined into top level declarations: classes and enums by name, the rest into globals.
function parseAngelScript(text) {
	const types = new Map();
	types.globals = [];
	const lines = text.split('\n');
	let namespace = '';
	for (let i = 0; i < lines.length; ++i) {
		const line = lines[i];
		const namespaceMatch = /^namespace (\S+) \{$/.exec(line);
		if (namespaceMatch) {
			namespace = namespaceMatch[1];
			continue;
		}
		if (line === '}' && namespace) {
			namespace = '';
			continue;
		}
		const typeMatch = /^(class|enum) ([A-Za-z_][\w<>, ]*?)(?: : [^{]+)? \{$/.exec(line);
		if (typeMatch) {
			const block = [line];
			while (i + 1 < lines.length && lines[i] !== '}') {
				block.push(lines[++i]);
			}
			const name = typeMatch[2].replace(/<.*$/, '');
			const fullName = namespace ? `${namespace}::${typeMatch[2]}` : typeMatch[2];
			const declaration = namespace ? `namespace ${namespace} {\n${block.join('\n')}\n}` : block.join('\n');
			if (!types.has(name)) {
				types.set(name, { name, fullName, namespace, kind: typeMatch[1], declaration });
			}
			continue;
		}
		if (line.trim() !== '' && !line.startsWith('//')) {
			types.globals.push(namespace ? `${namespace}::${line}` : line);
		}
	}
	return types;
}

function sortByDisplayName(items) {
	return [...items].sort((a, b) => a.displayName.localeCompare(b.displayName));
}

function slug(name) {
	return name.replace(/[^A-Za-z0-9]+/g, '-').replace(/^-|-$/g, '').toLowerCase();
}

/// AngelScript exposes a reflected field as a property without the member prefix: m_mass is get_mass()/set_mass().
function scriptName(property) {
	return property.script ? property.name.replace(/^m_/, '') : '';
}

function escapeText(text) {
	return String(text ?? '').replaceAll('|', '\\|').replaceAll('<', '&lt;').replaceAll('\n', ' ');
}

function escapeCode(text) {
	return String(text ?? '').replaceAll('|', '\\|');
}

function writePage(file, meta, lines) {
	const target = path.join(output, file);
	fs.mkdirSync(path.dirname(target), { recursive: true });
	const frontmatter = [
		'---',
		`title: ${JSON.stringify(meta.title)}`,
		`description: ${JSON.stringify(meta.description)}`,
		'editUrl: false',
		'lastUpdated: false',
	];
	if (meta.order !== undefined) {
		frontmatter.push('sidebar:', `  order: ${meta.order}`);
	}
	frontmatter.push('---', '');
	fs.writeFileSync(target, `${frontmatter.join('\n')}\n${lines.join('\n')}\n`);
}
