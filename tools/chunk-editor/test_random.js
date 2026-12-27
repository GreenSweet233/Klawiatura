const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {spawnSync} = require('node:child_process');
const {compile, generate, rng} = require('./random');
const raw = require('./chunks.json');
const catalog = compile(raw);
assert.deepEqual(catalog, require('../../assets/data/MarioForever/random/library.json'));
assert.deepEqual(compile({...raw,chunks:[...raw.chunks].reverse()}), catalog);
assert.deepEqual(generate(catalog,''),generate(catalog,'default'));
assert.notDeepEqual(generate(catalog,'A'),generate(catalog,'a'));
assert.deepEqual(Array.from({length:4}, rng('42').next),[0xcb9af173,0x0d24a074,0xd419a8ad,0x8ca63882]);
const first = raw.chunks.find(c=>c.id===catalog.pool[0].id);
for (const change of [{allowed:false},{source:'MarioForever/levels/8_2.json'},
  {height:479},{excluded_regions:[[1,2,3,4]]},{role:'end'},{data:{collisions:[]}}])
  assert.throws(()=>compile({chunks:[{...first,...change}]}));
assert.throws(()=>compile({chunks:[first,first]}));

// A wall of actor blocks can look like a completely flat collision map.
const wall = structuredClone(first);
wall.width=320;
wall.data=structuredClone(catalog.start);
wall.data.actors=[384,352,320,288,256].map(y=>({id:24,pos:[128,y]}));
assert.throws(()=>compile({chunks:[wall]}));
assert.ok(catalog.pool.some(c=>c.trimLeft>0));
for (const c of catalog.pool) {
  for (const g of c.collisions) for (const [cx] of g.cells) {
    const x=g.pos[0]+cx*g.cell_size[0];
    assert.ok(x>=0 && x+g.cell_size[0]<=c.width);
  }
}
// Sweep the engine's largest standing player box across every possible
// ordered join. Check the union of all collision grids and actor blocks,
// independently of the generator's per-column clearance checks.
function edge(chunk, right) {
  const w=Math.min(64,chunk.width), origin=right?chunk.width-w:0;
  const floor=Array(w).fill(false), blocked=Array(w).fill(false);
  function mark(x,y,width,height,solid) {
    for(let i=Math.max(0,x-origin);i<Math.min(w,x-origin+width);++i) {
      if (solid && y===416) floor[i]=true;
      if (y<416 && y+height>364) blocked[i]=true;
    }
  }
  for (const g of chunk.collisions) {
    const [cw,ch]=g.cell_size;
    for (const [x,y,f] of g.cells)
      mark(g.pos[0]+x*cw,g.pos[1]+y*ch,cw,ch,f===1);
  }
  for (const a of chunk.actors) if (a.id===24) mark(...a.pos,32,32,false);
  return floor.map((v,i)=>v && !blocked[i]);
}
function sweep(a,b) {
  const path=a.concat(b);
  for (let center=9;center+10<=path.length;++center)
    for(let x=center-9;x<center+10;++x) assert.ok(path[x]);
}
let pairs=0;
for(const a of [catalog.start,...catalog.pool,catalog.spacer]) {
  for(const b of [...catalog.pool,catalog.end,catalog.spacer]) {
    if (a===b && a!==catalog.spacer) continue;
    sweep(edge(a,true),edge(b,false));
    ++pairs;
  }
}
console.log('Walkable static joins:',pairs);
const seeds = ['','default','42','mario','20261226','雪山🌱',...Array.from({length:100},(_,i)=>String(i))];
const temp = fs.mkdtempSync(path.join(require('node:os').tmpdir(),'klaw-'));
function compare(lib, inputs, invalid=false, width=0) {
  const file = path.join(temp,'library.json');
  fs.writeFileSync(file,JSON.stringify(lib));
  const run = spawnSync(process.argv[2],[file,String(width)],{input:inputs.join('\n')+'\n',encoding:'utf8',maxBuffer:64<<20});
  if (run.error) throw run.error;
  assert.equal(run.status,0,run.stderr);
  const results = run.stdout.trim().split(/\r?\n/).map(line=>JSON.parse(line));
  assert.equal(results.length,inputs.length);
  for (const [i,level] of results.entries()) {
    if (invalid) {assert.equal(level,null); continue;}
    assert.deepEqual(level,generate(lib,inputs[i],width),inputs[i]);
    assert.equal(new Set(level.segments).size,level.segments.length);
    assert.equal(level.actors.filter(a=>a.id===1).length,1);
    assert.equal(level.actors.filter(a=>a.id===9).length,1);
    assert.equal(level.actors.filter(a=>a.id===10).length,2);
    assert.ok(level.actors.every((a,j)=>!j || a.pos[0]>=level.actors[j-1].pos[0]));
    assert.ok(level.collisions.length<=255 && level.size[0]<32768);
    for (const g of level.collisions) for (const [x,y] of g.cells) {
      assert.ok(x>=0 && y>=0 && x<g.size[0] && y<g.size[1]);
    }
  }
  return results;
}
try {
  const levels=compare(catalog,seeds);
  assert.ok(new Set(levels.map(l=>l.segments.join())).size>=100);
  for (const width of [1600,1920,3200,4001,6400,9600,12800]) {
    for (const level of compare(catalog,seeds.slice(0,10),false,width)) {
      assert.equal(level.size[0],width);
      assert.equal(level.bounds[2],width);
      assert.ok(level.regions.every(r=>r.layers.length && r.x+r.width<=width-609));
    }
  }
  for (const w of [1599,12801,-1]) compare(catalog,['invalid'],true,w);
  const weighted = {...catalog,pool:catalog.pool.map((c,i)=>({...c,left:20,right:20,weight:i+1}))};
  assert.ok(compare(weighted,seeds).some(l=>l.size[0] > 960 + l.segments.reduce(
    (sum,id)=>sum+catalog.pool.find(c=>c.id===id).width,0)));
  compare({...catalog,pool:catalog.pool.slice(0,1)},['single']);
  const broken=structuredClone(catalog.start);
  broken.collisions[0].cells.shift();
  const blocked=structuredClone(catalog.start);
  blocked.actors.push({id:24,pos:[288,384]});
  for (const invalid of [{...catalog,start:broken},{...catalog,start:blocked},null,{}, {...catalog,pool:[]}, {...catalog,version:1},
    {...catalog,pool:[{...catalog.pool[0],weight:0}]}, {...catalog,start:{width:32}}, {...catalog,start:catalog.end},
    {...catalog,pool:[{...catalog.pool[0],actors:[{id:1,pos:[0,415]}]}]}])
    compare(invalid,['bad'],true);
  console.log('PASS:',catalog.pool.length,'chunks,',seeds.length,'seeds x 2 catalogs, invalid input and single candidate');
} finally {
  fs.rmSync(temp,{recursive:true});
}
