// SPDX-License-Identifier: MIT
import assert from 'node:assert/strict';
import { spawn } from 'node:child_process';
import { once } from 'node:events';
import { mkdtempSync, readFileSync, realpathSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { createInterface } from 'node:readline';
import test from 'node:test';
import { fileURLToPath } from 'node:url';
import { checkedMode, confirmed, oneTimeApproval, permissionModes, resolvePermission } from '../permissions.mjs';
import { sessionOptions, updatedOptions } from '../host.mjs';

const option = (category, ...values) => ({id:category,category,currentValue:values[0],options:values.map(value=>({value}))});
const common = ['plan','accept-writes','yolo'];

test('common choices map to each provider’s actual advertised identifiers', () => {
  for (const [id,values] of Object.entries({
    claude:['plan','acceptEdits','bypassPermissions'],
    gemini:['plan','autoEdit','yolo'],
    qwen:['plan','auto-edit','yolo'],
    codex:['read-only','workspace-write','agent-full-access'],
  })) {
    const config = [option('mode',...values)];
    if (id === 'codex') config.push(option('collaboration_mode','default','plan'));
    for (const choices of [permissionModes(id),permissionModes(id,config)]) {
      assert.deepEqual(choices.slice(0,3).map(o=>o.value),common);
      assert.deepEqual(choices.slice(0,3).map(o=>o.label),['Plan','Accept writes','YOLO']);
      assert.deepEqual(choices.slice(0,3).map(o=>o.native),values);
      assert.equal(choices[2].danger,true);
    }
    for (const value of common) {
      const binding = resolvePermission(id,value,config);
      config[0].currentValue = binding.native;
      if (id === 'codex') {
        assert.equal(binding.collaboration,value === 'plan' ? 'plan' : 'default');
        config[1].currentValue = value === 'plan' ? 'default' : 'plan';
        assert.equal(confirmed(config,binding),false);
        config[1].currentValue = binding.collaboration;
      }
      assert.equal(confirmed(config,binding),true);
      config[0].currentValue = 'default';
      assert.equal(confirmed(config,binding),false);
    }
  }
  assert.equal(checkedMode('bypassPermissions'),'yolo');
  assert.equal(checkedMode('agent-full-access'),'yolo');
  assert.equal(checkedMode('workspace-write'),'accept-writes');
  assert.equal(checkedMode('acceptEdits'),'accept-writes');
  assert.throws(()=>checkedMode('unsupported'));
  assert.throws(()=>checkedMode('native:bad\nmode'));
});

test('live choices supersede presets, including grouped, legacy and provider-only modes', () => {
  const legacy = sessionOptions({modes:{currentModeId:'plan',availableModes:[
    {id:'plan'},{id:'build',name:'Build'}, {id:'review',name:'Code review'}]}});
  assert.deepEqual(permissionModes('opencode',legacy).map(o=>o.label),['Plan','Accept writes','YOLO','Build','Code review']);
  assert.equal(resolvePermission('opencode','native:build',legacy).native,'build');
  assert.throws(()=>resolvePermission('custom','yolo',legacy),/does not offer/);
  assert.throws(()=>resolvePermission('opencode','yolo',[option('mode','plan')]),/does not offer/);
  assert.throws(()=>resolvePermission('opencode','agent-managed',legacy),/exposes/);
  assert.equal(updatedOptions(legacy,[option('model','mini')])[1].currentValue,'plan');
  const uri='https://agentclientprotocol.com/protocol/session-modes#';
  const grouped=[{category:'mode',options:[{group:'agents',options:[
    {value:uri+'plan'},{value:uri+'agent'},{value:uri+'autopilot'},{value:'agent-managed'}]}]}];
  const choices=permissionModes('copilot',grouped);
  assert.deepEqual(choices.map(c=>c.value),['plan','native:'+uri+'agent','native:'+uri+'autopilot']);
  assert.equal(choices[2].danger,true);
  assert.throws(()=>resolvePermission('copilot','yolo',grouped),/does not offer/);
  assert.throws(()=>resolvePermission('codex','plan',[option('mode','read-only')]),/does not offer/);
  assert.throws(()=>resolvePermission('claude','yolo',[option('mode','default','plan')]),/does not offer/);
  assert.throws(()=>resolvePermission('custom','auto',[]),{code:'ACP_NO_MODE'});
  assert.ok(confirmed([],resolvePermission('custom','agent-managed',[])));
  assert.ok(!confirmed(legacy,{value:'agent-managed'}));
});

test('Copilot verifies permission and conversation mode independently', () => {
  const uri = 'https://agentclientprotocol.com/protocol/session-modes#';
  const mode = option('mode',uri+'agent',uri+'plan',uri+'autopilot');
  const approvals = {...option('permissions','off','auto','on'),id:'allow_all'};
  const options = [mode,approvals];
  const yolo = resolvePermission('copilot','yolo',options);
  assert.equal(yolo.native,uri+'agent');
  assert.equal(confirmed(options,yolo),false);
  approvals.currentValue='on';
  assert.equal(confirmed(options,yolo),true);
  mode.currentValue=uri+'autopilot';
  assert.equal(confirmed(options,yolo),false);
  const plan=resolvePermission('copilot','plan',options);
  mode.currentValue=uri+'plan';
  assert.equal(confirmed(options,plan),false);
  approvals.currentValue='off';
  assert.equal(confirmed(options,plan),true);
  assert.equal(resolvePermission('copilot','auto',options).allowAll,'auto');
  assert.equal(resolvePermission('copilot','accept-writes',options).once,'edit');
  assert.deepEqual(permissionModes('copilot',options).slice(0,3).map(c=>c.value),common);
});

test('assisted approvals require the matching type and a unique one-time option', () => {
  const config=[option('mode','plan','build')];
  const edit=resolvePermission('opencode','accept-writes',config);
  const all=resolvePermission('opencode','yolo',config);
  const always={optionId:'always',kind:'allow_always'};
  const once={optionId:'yes',kind:'allow_once'};
  const deny={optionId:'no',kind:'reject_once'};
  const file={toolCall:{kind:'edit'},options:[always,deny,once]};
  assert.equal(oneTimeApproval(edit,file),'yes');
  assert.equal(oneTimeApproval(all,file),'yes');
  for (const kind of ['delete','execute','other','read',undefined]) {
    const request={...file,toolCall:{kind,title:'Edit a file'}};
    assert.equal(oneTimeApproval(edit,request),undefined);
    assert.equal(oneTimeApproval(all,request),'yes');
  }
  for (const options of [[always,deny],[once,once],[once,{...always,optionId:'yes'}],[]])
    assert.equal(oneTimeApproval(all,{...file,options}),undefined);
  for (const binding of [resolvePermission('opencode','plan',config),
      resolvePermission('opencode','native:build',config),{value:'yolo'},{value:'agent-managed'}])
    assert.equal(oneTimeApproval(binding,file),undefined);
});

// Run the actual private bridge against a deterministic local ACP adapter.
// No provider account, project, or user configuration participates.
const server=fileURLToPath(new URL('../../../tools/acp-bridge/server.mjs',import.meta.url));
const fixture=fileURLToPath(new URL('./fixture.mjs',import.meta.url));
function bridge(dir, rejectMode='', onEvent=()=>{}) {
  const child=spawn(process.execPath,[server,'--werk','--stdio','--cwd',dir],{
    cwd:dir,env:{...process.env,WERK_ACP_PROFILES:'',WERK_ACP_CONFIG:join(dir,'profiles.json'),
      WERK_MCP_CONFIG:join(dir,'mcp.json'),WERK_FIXTURE_REJECT_MODE:rejectMode,
      WERK_FIXTURE_BUILD:'1',INITIAL_AGENT_MODE:'',
      ACP_BRIDGE_SCRIPTS:JSON.stringify({claude:fixture,codex:fixture,opencode:fixture})},
    stdio:['pipe','pipe','inherit'],
  });
  let next=0;
  const pending=new Map();
  const exit=once(child,'exit');
  createInterface({input:child.stdout}).on('line',line=>{
    const {ticket,event,data}=JSON.parse(line);
    if (event) return onEvent(data);
    pending.get(ticket)?.resolve(data);
    pending.delete(ticket);
  });
  child.once('exit',()=> {
    for (const request of pending.values()) request.reject(new Error('Bridge exited before replying'));
  });
  function call(method,params={}) {
    const ticket=++next;
    return new Promise((resolve,reject)=>{
      pending.set(ticket,{resolve,reject});
      child.stdin.write(JSON.stringify({ticket,method,params})+'\n');
    });
  }
  return {call,async stop(){child.stdin.end(); await exit;}};
}

test('one thread can change permissions in place, inherit again and survive a host restart', {timeout:20000}, async t=>{
  const dir=realpathSync(mkdtempSync(join(tmpdir(),'werk-permissions-')));
  let host=bridge(dir);
  t.after(async()=>{ await host.stop(); rmSync(dir,{recursive:true,force:true}); });
  const thread='thread-live';
  const agent='claude';
  const select=(mode,scope={})=>host.call('werk.setProfileMode',{id:agent,mode,...scope});
  const get=async()=> (await host.call('agents')).agents.find(p=>p.id===agent);
  const saved=()=>JSON.parse(readFileSync(join(dir,'profiles.json'),'utf8'))[0];
  assert.equal((await select('plan')).mode,'plan');
  const live=await host.call('open',{agent,thread});
  assert.equal(live.mode,'plan');
  const id=live.id;
  assert.match((await host.call('option',{id,optionId:'mode',value:'bypassPermissions'})).error,/Unsupported/);
  assert.match((await host.call('syncPermissions',{id,mode:'yolo'})).error,/Refresh/);
  assert.match((await select('yolo',{thread:'../invalid'})).error,/thread/);
  assert.equal((await select('yolo',{thread})).mode,'yolo');
  const switched=await host.call('syncPermissions',{id,mode:'yolo'});
  assert.equal(switched.configOptions.find(o=>o.category==='mode').currentValue,'bypassPermissions');
  assert.deepEqual(saved(),{kind:'preset',id:agent,mode:'plan',threadModes:{[thread]:'yolo'}});
  assert.equal((await get()).mode,'plan');
  const other=await host.call('open',{agent,thread:'thread-other'});
  assert.equal(other.mode,'plan');
  await host.call('close',{id:other.id});
  await host.call('close',{id});
  await host.stop();

  host=bridge(dir);
  const reopened=await host.call('open',{agent,thread});
  assert.equal(reopened.mode,'yolo');
  assert.equal((await select('',{thread})).mode,'plan');
  assert.equal(saved().threadModes,undefined);
  assert.match((await host.call('prompt',{id:reopened.id,text:'fixture only'})).error,/saved permission changed/);
  assert.equal((await host.call('syncPermissions',{id:reopened.id,mode:'plan'})).mode,'plan');
  await host.call('close',{id:reopened.id});
  await host.stop();

  // A successful RPC with unchanged config is still a refusal.
  host=bridge(dir,'bypassPermissions');
  const denied=await select('yolo');
  assert.match(denied.error,/did not confirm/);
  assert.equal((await get()).mode,'plan');
  assert.equal(saved().mode,'plan');
  const untouched=await host.call('open',{agent});
  assert.equal(untouched.mode,'plan');
  await host.call('close',{id:untouched.id});
});

test('only explicit Werk policies approve matching requests on a running ACP turn', {timeout:20000}, async t=>{
  const dir=realpathSync(mkdtempSync(join(tmpdir(),'werk-requests-')));
  let id;
  const answers=[], prompted=[], failures=[];
  const host=bridge(dir,'',event=>{
    if (event.type==='permission') {
      prompted.push(event.data.toolCall.kind);
      void host.call('permission',{id,requestId:event.data.requestId,optionId:'no'});
    }
    if (event.type==='permission-answered') answers.push(event.data.optionId);
    if (event.type==='turn' && event.data.state==='failed') failures.push(event.data.message);
  });
  t.after(async()=>{ await host.stop(); rmSync(dir,{recursive:true,force:true}); });
  const agent='opencode';
  const select=async mode=>{
    const saved=await host.call('werk.setProfileMode',{id:agent,mode});
    assert.equal(saved.mode,mode);
    if (id) assert.equal((await host.call('syncPermissions',{id,mode})).mode,mode);
  };
  await select('accept-writes');
  id=(await host.call('open',{agent})).id;
  assert.ok(id);
  const request=async kind=>{
    const response=await host.call('prompt',{id,text:'request-'+kind});
    assert.equal(response.error,undefined);
    assert.deepEqual(failures,[]);
  };
  await request('edit');
  await request('execute');
  assert.deepEqual(prompted,['execute']);
  assert.deepEqual(answers,['yes','no']);
  await select('yolo');
  await request('execute');
  await select('plan');
  await request('edit');
  assert.deepEqual(prompted,['execute','edit']);
  assert.deepEqual(answers,['yes','no','yes','no']);
  await host.call('close',{id});
});
