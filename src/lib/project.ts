// Everything the site says about versions, vehicles and releases is read from the mod's own repository at
// build time, so the website can't drift from the code.
import { readFileSync } from 'node:fs';
import { resolve } from 'node:path';
import { marked } from 'marked';

// The site lives in the mod repository, so Astro's working directory is the repo root.
// KEROSENE_ROOT overrides it for CI.
const root = process.env.KEROSENE_ROOT ?? process.cwd();
const read = (rel: string) => readFileSync(resolve(root, rel), 'utf8');

// ---------------------------------------------------------------------------------------------
//  Version (src/version.h)
// ---------------------------------------------------------------------------------------------
const versionH = read('src/version.h');
const define = (name: string) => versionH.match(new RegExp(`#define\\s+${name}\\s+"([^"]*)"`))?.[1] ?? '';

export const version = define('KEROSENE_VERSION_STRING');
export const gameBuild = define('KEROSENE_GAME_BUILD_STR');

// ---------------------------------------------------------------------------------------------
//  Vehicle list (data/vehicles.txt)
// ---------------------------------------------------------------------------------------------
export interface VehicleCategory { name: string; models: string[] }

export const vehicleCategories: VehicleCategory[] = (() => {
  const map = new Map<string, string[]>();
  for (const line of read('data/vehicles.txt').split(/\r?\n/)) {
    if (!line.trim() || line.startsWith('#')) continue;
    const [cat, model] = line.split('|');
    if (!map.has(cat)) map.set(cat, []);
    map.get(cat)!.push(model);
  }
  return [...map].map(([name, models]) => ({ name, models }));
})();

export const vehicleCount = vehicleCategories.reduce((n, c) => n + c.models.length, 0);

// ---------------------------------------------------------------------------------------------
//  Changelog (CHANGELOG.md)
// ---------------------------------------------------------------------------------------------
export interface Release {
  version: string;
  date: string;
  slug: string;
  intro: string;
  sections: { title: string; html: string }[];
}

marked.use({ gfm: true, breaks: false });

export const releases: Release[] = (() => {
  const text = read('CHANGELOG.md');
  const chunks = text.split(/^## /m).slice(1);
  return chunks.map((chunk) => {
    const [head, ...rest] = chunk.split(/\r?\n/);
    const m = head.match(/^(\S+)\s*(?:\(([^)]+)\))?/);
    const ver = m?.[1] ?? head.trim();
    const body = rest.join('\n');
    // Sections are plain lines ("Added", "Fixed", ...) followed by a list or paragraphs.
    const parts = body.split(/^(Added|Fixed|Changed|Removed|Known issues|Research notes)\s*$/m);
    const intro = parts[0].trim();
    const sections: Release['sections'] = [];
    for (let i = 1; i < parts.length; i += 2) {
      sections.push({ title: parts[i], html: marked.parse(parts[i + 1].trim(), { async: false }) as string });
    }
    return {
      version: ver,
      date: m?.[2] ?? '',
      slug: 'v' + ver.replace(/\./g, '-'),
      intro: intro ? (marked.parse(intro, { async: false }) as string) : '',
      sections,
    };
  });
})();
