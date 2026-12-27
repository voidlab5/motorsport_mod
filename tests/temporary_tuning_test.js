'use strict';
const assert = require('node:assert/strict');
const { TemporaryTuningTrial, trialF32Bits } = require('../tools/temporary-tuning-controller.js');
const identity = { entity:'e', id:'i', index:3, component:'c', stride:1504, multiplier:51, field:'f' };
const create = () => new TemporaryTuningTrial({expected:identity, baseline:0, requested:-5, durationMs:1000, now:0});
function setup() {
  let state={...identity,value:0,bits:trialF32Bits(0)};
  const writes=[];
  return { writes, get state(){return state;}, set state(v){state=v;}, backend:{
    observe:()=>state&&({...state}),
    write:(v,expected,bits)=>{ assert(state); assert.equal(state.id,expected.id); assert.equal(state.bits,bits); writes.push(v); state={...state,value:v,bits:trialF32Bits(v)};return {...state}; }
  }};
}
{
  const t=create(), m=setup(); assert.equal(t.tick(1,m.backend).state,'armed');
  assert.equal(t.tick(2,m.backend,{startAllowed:true}).state,'active');
  assert.equal(t.tick(1001,m.backend).state,'active');
  assert.equal(t.tick(1002,m.backend).state,'restored'); assert.deepEqual(m.writes,[-5,0]); assert(t.restoreVerified);
}
{
  const t=create(), m=setup(); m.state={...m.state,id:'wrong'};
  assert.equal(t.tick(1,m.backend,{startAllowed:true}).state,'refused'); assert.equal(m.writes.length,0);
}
{
  const t=create(), m=setup(); t.tick(1,m.backend,{startAllowed:true});
  let previous=m.state; m.state=null; assert.equal(t.tick(10,m.backend).state,'restore-pending'); assert.deepEqual(m.writes,[-5]);
  m.state={...previous,id:'reused'}; assert.equal(t.tick(100,m.backend).state,'restore-pending'); assert.deepEqual(m.writes,[-5]);
  m.state=previous; assert.equal(t.tick(101,m.backend).state,'restored'); assert.deepEqual(m.writes,[-5,0]);
}
{
  const t=create(), m=setup(); t.tick(1,m.backend,{startAllowed:true});
  assert.equal(t.tick(2,m.backend,{abortRequested:true}).state,'restored'); assert.deepEqual(m.writes,[-5,0]);
}
{
  const t=create(), m=setup(); t.tick(1,m.backend,{startAllowed:true}); m.state={...m.state,value:3,bits:trialF32Bits(3)};
  assert.equal(t.tick(2,m.backend).state,'conflict'); assert.deepEqual(m.writes,[-5]);
}
{
  const t=create(), m=setup(); t.tick(1,m.backend,{startAllowed:true}); m.state={...m.state,value:0,bits:trialF32Bits(0)};
  assert.equal(t.tick(2,m.backend).state,'restored'); assert.deepEqual(m.writes,[-5]); assert(t.restoreVerified);
}
{
  const t=create(), m=setup(); const setter=m.backend.write;
  m.backend.write=(v,e,b)=>{if(v===-5){setter(v,e,b);throw Error('lost set response');}return setter(v,e,b);};
  assert.equal(t.tick(1,m.backend,{startAllowed:true}).state,'restored'); assert.deepEqual(m.writes,[-5,0]);
}
{
  const t=create(), m=setup(); t.tick(1,m.backend,{startAllowed:true});
  assert.equal(t.tick(-1,m.backend).state,'restored'); assert.deepEqual(m.writes,[-5,0]);
}
{
  const t=create(),m=setup();assert.equal(t.tick(10000,m.backend,{startAllowed:true}).state,'refused');assert.equal(m.writes.length,0);
}
assert.throws(()=>new TemporaryTuningTrial({expected:identity,baseline:0,requested:-30,durationMs:1000,now:0}));
assert.throws(()=>new TemporaryTuningTrial({expected:identity,baseline:0,requested:-5,durationMs:60001,now:0}));
console.log('11 temporary tuning controller checks passed');
