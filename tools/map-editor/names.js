// Readable names for the game's object catalog (table 5843), for the editor's gallery, lists and inspector.
//
// Where they come from (checked against the 1997 data):
// - The four races are the setup screen's own words (title strings: "Union", "Scorp", "Darken", "Merc"), and
//   every model's texture names start with its race's letter: H (Union), S (Scorp), D (Darken), M (Merc), e.g.
//   HBL1ASID, SHQTASDE, DCHASSID, MPWRAALL.
// - Vehicle and building names are the LAB's (Data\LABTEXT.DAT, "View HAWCs and Installations"): "Union Sentry
//   HAWC", "Electro-chemical Power Plant", "Pop-Up Turret"... A catalog row is matched to its LAB entry by its
//   class (catalog column 3) for vehicles (141 Sentry, 142 Tactical Defense, 143 Cruiser, 144 Heavy Assault,
//   161 Armored Support Vehicle, 181/182 Airborne Insurgence Platform, 22-24 the races' foot soldiers: the LAB
//   lists each race's vehicles in that order) and by the texture code for buildings (PWR power plant, POP pop-up
//   turret, BRDG bridge, CHAS chassis plant...).
// - Scenery has no LAB entry; its names say what it is (tree, rock, river piece) and its environment comes from
//   catalog column 4 (5 desert, 6 ice, 7 green, 8 dark) or the texture's first letter.
// Every name is a label only: rows keep their catalog numbers, shown on hover.
(function (root) {
"use strict";

const RACE = { H: "Union", S: "Scorp", D: "Darken", M: "Merc" };
const ENV_OF_TYPE = { 5: "desert", 6: "ice", 7: "green", 8: "dark" };
const ENVS = ["desert", "ice", "green", "dark"];
const ENV_OF_LETTER = { D: "desert", I: "ice", G: "green", M: "dark", S: "desert", H: "ice" };
const VEHICLE = {
  141: "Sentry HAWC", 142: "Tactical Defense HAWC", 143: "Cruiser HAWC", 144: "Heavy Assault HAWC",
  161: "Armored Support Vehicle", 181: "Airborne Insurgence Platform", 182: "Airborne Insurgence Platform",
};
const SOLDIER = { Union: "Union Soldier", Scorp: "Scorp Imperial Warrior", Darken: "Darken Infantry", Merc: "Bendian Mercenary" };
// Building texture codes (letters 2-5 of the first texture name, race letter dropped) -> LAB name.
const BUILDING = [
  [/^(RKT|AUT|MSN)/, (c) => (c.cls === 231 ? "Sweep Turret" : "Rocket Tower")],
  [/^POP/, () => "Pop-Up Turret"], [/^PCB/, () => "Pop-Up Control Building"],
  [/^BRDG/, () => "Bridge"], [/^BCB/, () => "Bridge Control Building"],
  [/^CHAS/, () => "Chassis Assembly Plant"], [/^GEN/, () => "Shield Generator"],
  [/^HQT/, () => "Headquarters"], [/^CITI/, () => "Headquarters"],
  [/^MAIA/, () => "Motor Pool"], [/^PWR/, () => "Electro-chemical Power Plant"],
  [/^SLOI/, () => "Silo"], [/^LAB/, () => "Research Laboratory"], [/^WEPI/, () => "Weapons Depot and Refinery"],
  [/^BELA/, () => "Elevator"], [/^COMI/, () => "LATLON Communications Array"],
  [/^MCB/, () => "Mine Field Control Building"],
];
const RIVER = { RE: "river end", RT: "river bend", RV: "river straight", RY: "river fork" };

/** Each catalog row's race. Vehicles are listed race by race, each block ending with the race's foot soldier
    (class 22-24), so a vehicle takes its block's race: the commonest first letter of the block's textures
    (one model per block uses another race's textures, e.g. row 1's MJ*). Other rows: their texture's letter. */
function races(catalog) {
  const out = [], first = (c) => (c.tex || "").toUpperCase()[0];
  let block = [];
  catalog.forEach((c, i) => {
    out[i] = RACE[first(c)] ?? null;
    if (c.kind !== 3 || !(VEHICLE[c.cls] || (c.cls >= 22 && c.cls <= 24))) return;
    block.push(i);
    if (c.cls >= 22 && c.cls <= 24) {
      const n = {}; for (const k of block) { const L = first(catalog[k]); if (RACE[L]) n[L] = (n[L] || 0) + 1; }
      const best = Object.keys(n).sort((a, b) => n[b] - n[a])[0];
      for (const k of block) out[k] = RACE[best] ?? out[k];
      block = [];
    }
  });
  return out;
}

/** Name and category of one catalog entry ({cls, kind, type, tex: first texture name, race}). */
function describe(c) {
  const tex = (c.tex || "").toUpperCase(), L = tex[0], race = c.race !== undefined ? c.race : RACE[L];
  const env = ENV_OF_TYPE[c.type] ?? (c.kind === 1 && ENV_OF_LETTER[L]) ?? null;
  const withEnv = (n) => (env ? `${n} (${env})` : n);
  if (c.kind === 3 && VEHICLE[c.cls]) {          // the Scorp's class 143 is the LAB's "Scorp Heavy Assault HAWC" (a multipedal cruiser)
    const v = race === "Scorp" && c.cls === 143 ? "Heavy Assault HAWC" : VEHICLE[c.cls];
    return { name: `${race ?? ""} ${v}`.trim(), cat: "vehicles" };
  }
  if (c.kind === 3 && c.cls >= 22 && c.cls <= 24) return { name: SOLDIER[race] ?? "Foot soldier", cat: "vehicles" };
  if (c.kind === 3) {
    const code = tex.slice(1);
    for (const [re, f] of BUILDING) if (re.test(code)) return { name: `${race ? race + " " : ""}${f(c)}`, cat: "buildings" };
    return { name: `${race ? race + " " : ""}building`, cat: "buildings" };
  }
  if (c.cls === 237) return { name: `${RACE[tex[0]] ?? ""} ${c.max && c.max[2] < 100 ? "fence segment" : "perimeter fence"}`.trim(), cat: "buildings" };
  if (c.cls === 251) {
    const k = RIVER[tex.slice(1, 3)] ?? (tex.includes("RIVR") ? "river straight" : "river piece");
    return { name: withEnv(k[0].toUpperCase() + k.slice(1) + (/2/.test(tex.slice(3, 4)) ? " (b)" : "")), cat: "terrain", env };
  }
  if (c.cls === 255) return { name: withEnv("Tree"), cat: "scenery", env };
  if (c.cls === 253) return { name: withEnv(/MOUNT/.test(tex) ? "Mountain" : /^MV/.test(tex) ? "Boulder" : "Rock"), cat: "terrain", env };
  if (c.cls === 252) return { name: withEnv(/COT/.test(tex) ? "Mesa corner" : /CIT/.test(tex) ? "Mesa block" : "Mesa wall"), cat: "terrain", env };
  if (c.cls === 250) return { name: "Ridge (takes the map's rock)", cat: "terrain", env: null };
  if (c.cls === 500) return { name: "Trigger zone", cat: "triggers" };
  if (c.cls === 551) return { name: "Health crate", cat: "triggers" };
  if (c.cls === 552) return { name: "Ammo crate", cat: "triggers" };
  if (c.cls === 553) return { name: "Supply crate", cat: "triggers" };
  if (c.cls === 570) return { name: "Mine", cat: "triggers" };
  return { name: `Object (class ${c.cls})`, cat: "scenery" };
}

// Terrain: what shapes the land (ridges, mesas, rocks, mountains, river pieces); scenery: trees. `env` is the
// environment whose palette colours (186-245) the piece's textures use: on a map of another environment those
// colours come out wrong, so the gallery puts the map's own environment first.
const CATEGORIES = [["all", "All"], ["vehicles", "Vehicles"], ["buildings", "Buildings"], ["terrain", "Terrain"], ["scenery", "Trees"], ["triggers", "Items & triggers"]];
root.GNomeNames = { describe, races, CATEGORIES, RACE, ENVS };
if (typeof module === "object" && module.exports) module.exports = root.GNomeNames;
})(globalThis);
