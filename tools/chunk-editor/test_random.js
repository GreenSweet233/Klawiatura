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
const seeds = ['','default','42','mario','20261226','雪山🌱',...Array.from({length:100},(_,i)=>String(i))];
const temp = fs.mkdtempSync(path.join(require('node:os').tmpdir(),'klaw-'));
function compare(lib, inputs, invalid=false) {
  const file = path.join(temp,'library.json');
  fs.writeFileSync(file,JSON.stringify(lib));
  const run = spawnSync(process.argv[2],[file],{input:inputs.join('\n')+'\n',encoding:'utf8',maxBuffer:64<<20});
  if (run.error) throw run.error;
  assert.equal(run.status,0,run.stderr);
  const results = run.stdout.trim().split(/\r?\n/).map(line=>JSON.parse(line));
  assert.equal(results.length,inputs.length);
  for (const [i,level] of results.entries()) {
    if (invalid) {assert.equal(level,null); continue;}
    assert.deepEqual(level,generate(lib,inputs[i]),inputs[i]);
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
  const weighted = {...catalog,pool:catalog.pool.map((c,i)=>({...c,left:20,right:20,weight:i+1}))};
  assert.ok(compare(weighted,seeds).some(l=>l.size[0] > 960 + l.segments.reduce(
    (sum,id)=>sum+catalog.pool.find(c=>c.id===id).width,0)));
  compare({...catalog,pool:catalog.pool.slice(0,1)},['single']);
  for (const invalid of [null,{}, {...catalog,pool:[]}, {...catalog,version:2},
    {...catalog,pool:[{...catalog.pool[0],weight:0}]}, {...catalog,start:{width:32}}, {...catalog,start:catalog.end},
    {...catalog,pool:[{...catalog.pool[0],actors:[{id:1,pos:[0,415]}]}]}])
    compare(invalid,['bad'],true);
  console.log('PASS:',catalog.pool.length,'chunks,',seeds.length,'seeds x 2 catalogs, invalid input and single candidate');
} finally {
  fs.rmSync(temp,{recursive:true});
}
