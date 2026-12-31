// Runs the built site's own modules under Node, one ROM at a time, and checks
// every track of the ZIP against site.json.
//
//     node web/test.mjs SITE_DIR ROM... [--zip OUT.zip]
import { readFile, open } from 'node:fs/promises';
import { resolve } from 'node:path';
import { pathToFileURL } from 'node:url';

const args = process.argv.slice(2);
const zipAt = args.indexOf('--zip');
const zipPath = zipAt < 0 ? null : args.splice(zipAt, 2)[1];
const [dir, ...roms] = args;
const at = name => resolve(dir, name);
const { load, gunzip, sha1 } = await import(pathToFileURL(at('engine.js')));
const { assemble } = await import(pathToFileURL(at('assemble.js')));
const site = JSON.parse(await readFile(at('site.json'), 'utf8'));
const wasm = await readFile(at('convert.wasm'));

for (const path of roms) {
  const started = performance.now();
  const rom = new Uint8Array(await readFile(path));
  const region = site.roms[await sha1(rom)];
  if (!region) throw Error(`${path}: unsupported ROM`);
  let converted;
  const disc = await load(wasm);
  const run = async (kind, { entry, data, frame }) => {
    if (kind === 'build') {
      const [common, part] = await Promise.all(
        ['common', region].map(async n => gunzip(await readFile(at(`${n}.bin.gz`)))));
      const begin = performance.now();
      data = (await load(wasm)).build(common, part, rom);
      converted = performance.now() - begin;
      return { data };
    }
    const out = entry.data ? disc.mode1(data, frame) : disc.flac(await readFile(at(entry.flac)), entry.bytes);
    if (await sha1(out) !== entry.sha1) throw Error(`${entry.file} failed its checksum`);
    return { data: out, crc: disc.crc32(out) };
  };
  const zip = zipPath && await open(zipPath, 'w');
  await assemble({ site, region, rom, run, ahead: 1, say: () => {}, progress: () => {},
    write: async data => { await zip?.write(data); } });
  await zip?.close();
  console.log(`${region}: all ${site.tracks.length} tracks match; converted in ${(converted / 1000).toFixed(2)} s, ` +
    `${((performance.now() - started) / 1000).toFixed(1)} s in all on one thread`);
}
