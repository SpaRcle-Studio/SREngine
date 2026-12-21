import { defineConfig } from 'astro/config';
import starlight from '@astrojs/starlight';
import fs from 'node:fs';

// Each version is built separately from its branch and deployed to its own folder: /latest/, /1.0/ and so on.
const version = process.env.DOCS_VERSION;
const branch = process.env.DOCS_BRANCH ?? 'dev';
const base = version ? `/${version}` : '';

// The pages exist only when the build had the engine export, see scripts/generate-reference.mjs.
const hasReference = fs.existsSync(new URL('./src/content/docs/reference/api/enums.md', import.meta.url));
const referenceItems = hasReference
	? [
			{ slug: 'reference/api' },
			{ slug: 'reference/api/enums' },
			{ label: 'Components', translations: { ru: 'Компоненты' }, collapsed: true, items: [{ autogenerate: { directory: 'reference/api/components' } }] },
			{ label: 'Classes', translations: { ru: 'Классы' }, collapsed: true, items: [{ autogenerate: { directory: 'reference/api/classes' } }] },
			{ label: 'Scripting', translations: { ru: 'Скрипты' }, collapsed: true, items: [{ autogenerate: { directory: 'reference/api/scripting' } }] },
		]
	: [{ slug: 'reference/api' }];

export default defineConfig({
	site: 'https://docs.sparcles.dev',
	base: base || '/',
	trailingSlash: 'always',
	integrations: [
		starlight({
			title: 'SpaRcle Engine',
			description: 'Documentation of SpaRcle Engine, a cross-platform 2D/3D game engine in C++.',
			logo: { src: './src/assets/logo.png' },
			favicon: '/favicon.ico',
			head: [
				{ tag: 'link', attrs: { rel: 'icon', href: `${base}/favicon-light.ico`, media: '(prefers-color-scheme: dark)' } },
				{ tag: 'link', attrs: { rel: 'apple-touch-icon', href: `${base}/apple-touch-icon.png` } },
			],
			defaultLocale: 'root',
			locales: {
				root: { label: 'English', lang: 'en' },
				ru: { label: 'Русский', lang: 'ru' },
			},
			social: [
				{ icon: 'github', label: 'GitHub', href: 'https://github.com/SpaRcle-Studio/SREngine' },
				{ icon: 'discord', label: 'Discord', href: 'https://discord.gg/NHuhNwFtYQ' },
				{ icon: 'youtube', label: 'YouTube', href: 'https://www.youtube.com/@sparcle-studio' },
			],
			editLink: {
				baseUrl: `https://github.com/SpaRcle-Studio/SREngine/edit/${branch}/Documentation/`,
			},
			lastUpdated: true,
			expressiveCode: {
				shiki: { langAlias: { angelscript: 'cpp', srsl: 'glsl' } },
			},
			customCss: [
				'@fontsource/ibm-plex-sans/400.css',
				'@fontsource/ibm-plex-sans/600.css',
				'@fontsource/jetbrains-mono/400.css',
				'@fontsource/oxanium/600.css',
				'./src/styles/custom.css',
			],
			components: {
				LanguageSelect: './src/components/LanguageSelect.astro',
			},
			sidebar: [
				{
					label: 'Getting started',
					translations: { ru: 'Начало работы' },
					items: [
						{ slug: 'getting-started/installation' },
						{ slug: 'getting-started/first-project' },
						{ slug: 'getting-started/editor-overview' },
						{ slug: 'getting-started/first-scene-and-script' },
						{ slug: 'getting-started/exporting-a-game' },
					],
				},
				{
					label: 'Building from source',
					translations: { ru: 'Сборка из исходников' },
					items: [
						{ slug: 'getting-started/building-windows' },
						{ slug: 'getting-started/building-linux' },
					],
				},
				{
					label: 'Manual',
					translations: { ru: 'Руководство' },
					items: [
						{ label: 'Scenes', translations: { ru: 'Сцены' }, items: [{ autogenerate: { directory: 'manual/scenes' } }] },
						{ label: 'Scripting', translations: { ru: 'Скрипты' }, items: [{ autogenerate: { directory: 'manual/scripting' } }] },
						{ label: 'Rendering', translations: { ru: 'Рендер' }, items: [{ autogenerate: { directory: 'manual/rendering' } }] },
						{ label: 'Animation', translations: { ru: 'Анимация' }, items: [{ autogenerate: { directory: 'manual/animation' } }] },
						{ label: 'Physics', translations: { ru: 'Физика' }, items: [{ autogenerate: { directory: 'manual/physics' } }] },
						{ label: 'Terrain', translations: { ru: 'Террейн' }, items: [{ autogenerate: { directory: 'manual/terrain' } }] },
						{ label: 'Water', translations: { ru: 'Вода' }, items: [{ autogenerate: { directory: 'manual/water' } }] },
						{ label: 'Audio', translations: { ru: 'Звук' }, items: [{ autogenerate: { directory: 'manual/audio' } }] },
						{ label: 'UI', translations: { ru: 'UI' }, items: [{ autogenerate: { directory: 'manual/ui' } }] },
						{ label: 'Networking', translations: { ru: 'Сеть' }, items: [{ autogenerate: { directory: 'manual/networking' } }] },
					],
				},
				{
					label: 'Tools',
					translations: { ru: 'Инструменты' },
					items: [{ slug: 'guides/automation' }],
				},
				{
					label: 'Reference',
					translations: { ru: 'Справочник' },
					items: [{ slug: 'reference/srsl' }],
				},
				{
					label: 'API reference',
					translations: { ru: 'Справочник API' },
					collapsed: true,
					items: referenceItems,
				},
				{
					label: 'Project',
					translations: { ru: 'Проект' },
					items: [{ slug: 'roadmap' }, { slug: 'community/contributing' }],
				},
			],
		}),
	],
	redirects: {
		'/Installation': `${base}/getting-started/installation/`,
		'/LinuxBuild': `${base}/getting-started/building-linux/`,
		'/WindowsBuild': `${base}/getting-started/building-windows/`,
		'/Contributing': `${base}/community/contributing/`,
		'/Roadmap': `${base}/roadmap/`,
		'/Documentation': `${base}/reference/srsl/`,
	},
});
