const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict');
const html=fs.readFileSync(__dirname+'/../tools/field_desk.html','utf8');
const scripts=Array.from(html.matchAll(/<script>([^]*?)<\/script>/g),m=>m[1]);
const {parse,analyze,demo,story,difference,scorecard}=vm.runInNewContext(scripts[0]+';({parse,analyze,demo,story,difference,scorecard})');
const rows=parse(demo()).rows;
assert.equal(analyze(rows,'all','0','all').n,72);
assert.equal(analyze(rows,'41','1','all').n,8);
assert.equal(analyze(rows,'all','1','ble').wifi,0);
const [head,row]=demo().split('\n');
assert.ok(row.includes(',,,,'));
const data=parse([head,row.replace('AIRTAG','<img>').replace(',,,,',',private,,,'),row,'garbage'].join('\r\n'));
assert.equal(data.rows.length,1);assert.equal(data.skipped,2);
assert.equal(data.rows[0].type,'OTHER');
assert.doesNotMatch(JSON.stringify(data),/private|img|abcdef/);
assert.throws(()=>parse('type,mac'));
assert.doesNotMatch(html,/innerHTML|fetch\(|XMLHttpRequest|localStorage|https?:/);
const lab=analyze(rows,"41","1","all");
assert.match(scorecard(lab,"camera=1,SKIMMER=2"),/MET  CAMERA.*\nSHORT  SKIMMER  0 \/ 2\nEXTRA/);
for(const text of ["CAMERA=1,CAMERA=1","X=1","META=-1","META=0","<img>=1"])assert.match(scorecard(lab,text),/^Enter/);
assert.equal(difference(lab,lab),"Change in records  0");
assert.match(difference(lab,analyze(rows,"41","0","all")),/-16/);
assert.match(story(lab,true),/0s and 672s/);
assert.doesNotMatch(story(lab,false),/after boot/);
assert.match(story(analyze([],"all","all","all"),false),/Quiet/);
new vm.Script(scripts[1]);
console.log('Field Desk filters, input validation and aggregate-only rendering PASS');

// Exercise the toolbar, scorecard and reset together, without a browser dependency.
class Element {
  constructor(text='',value=''){this.value=value;this.textContent=text;this.style={};this.children=[];}
  add(option){if(!this.children.length)this.value=option.value;this.append(option);}
  append(...children){this.children.push(...children);}
  replaceChildren(){this.children=[];this.value='';this.textContent='';}
  get selectedOptions(){return this.children.filter(c=>c.value===this.value);}
}
const els=Object.fromEntries([...html.matchAll(/\bid="([^"]+)"/g)].map(m=>[m[1],new Element()]));
for(const [id,options] of [['mode',['0','1','all']],['radio',['all','wifi','ble']]])
  for(const opt of options)els[id].add(new Element(opt,opt));
let printed=false;
const document={getElementById:id=>els[id],createElement:()=>new Element()};
vm.runInNewContext(scripts.join('\n'),{document,Option:Element,window:{print(){printed=true;}}});
els.demo.onclick();
assert.match(els.total.textContent,/^72 records/);
els.boot.value='41';els.other.value='42';els.other.onchange();
assert.match(els.comparison.textContent,/Boot 41 vs 42/);
els.expect.value='CAMERA=1';els.expect.oninput();
assert.match(els.score.textContent,/MET  CAMERA/);
els.radio.value='ble';els.radio.onchange();
assert.match(els.score.textContent,/SHORT  CAMERA/);
els.print.onclick();assert.ok(printed);
els.clear.onclick();
assert.equal(els.results.hidden,true);assert.equal(els.expect.value,'');
assert.equal(els.boot.children.length+els.other.children.length,0);
console.log('Field Desk sample, comparison, lab, print and reset controls PASS');
