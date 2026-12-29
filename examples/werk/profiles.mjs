// SPDX-License-Identifier: MIT
// Local launch authority. Neither the browser nor a remote ACP peer can write
// these profiles. Desktop registration uses only the private stdio channel.
import { randomUUID } from 'node:crypto';
import { checkedMode } from './permissions.mjs';
export { checkedMode } from './permissions.mjs';
import { accessSync, constants, mkdirSync, readFileSync, renameSync, statSync, unlinkSync, writeFileSync } from 'node:fs';
import { homedir } from 'node:os';
import { dirname, isAbsolute, join } from 'node:path';

export function cliPresets(onPath) {
  return {
    gemini: {name:'Gemini CLI', cli:onPath('gemini'), args:['--acp'], mode:'default'},
    opencode: {name:'OpenCode', cli:onPath('opencode'), args:['acp'], mode:'plan'},
    qwen: {name:'Qwen Code', cli:onPath('qwen'), args:['--acp'], mode:'default'},
    copilot: {name:'GitHub Copilot', cli:onPath('copilot'), args:['--acp','--stdio'], mode:'plan'},
    goose: {name:'Goose', cli:onPath('goose'), args:['acp'], mode:'plan'},
  };
}

function address(raw, socket) {
  const url = URL.parse(raw);
  const local = url && ['127.0.0.1','[::1]','localhost'].includes(url.hostname);
  if (!url || url.username || url.password || url.search || url.hash ||
      !(url.protocol === (socket ? 'wss:' : 'https:') || (local && url.protocol === (socket ? 'ws:' : 'http:'))))
    throw new Error(`Use ${socket ? 'wss' : 'https'}:// or a loopback address, without credentials, query or fragment.`);
  return socket ? url.href : url.href.replace(/\/+$/, '');
}

export function checkedThread(id) {
  if (typeof id !== 'string' || !/^thread-[a-zA-Z0-9_.-]{1,160}$/.test(id)) throw new Error('Select a Werk thread.');
  return id;
}

function validate(data) {
  if (typeof data?.id !== 'string' || !/^[a-z][a-z0-9_-]{0,62}$/.test(data.id)) throw new Error('Invalid provider ID.');
  if (data.kind === 'preset') return {id:data.id,kind:'preset',mode:checkedMode(data.mode)};
  if (typeof data.name !== 'string' || !data.name.trim() || data.name.length > 120) throw new Error('Enter a provider name.');
  const profile = {id:data.id,name:data.name.trim(),kind:data.kind ?? 'cli'};
  if (profile.kind === 'openai') {
    profile.endpoint = address(data.endpoint, false);
    if (data.apiKeyEnv) {
      if (typeof data.apiKeyEnv !== 'string' || !/^[A-Z][A-Z0-9_]*_(API_KEY|TOKEN)$/.test(data.apiKeyEnv))
        throw new Error('Enter a host environment variable ending in _API_KEY or _TOKEN, not the key itself.');
      profile.apiKeyEnv = data.apiKeyEnv;
    }
    if (data.modelId) {
      if (typeof data.modelId !== 'string' || data.modelId.length > 200 || !data.modelId.trim()) throw new Error('Invalid model ID.');
      profile.modelId = data.modelId.trim();
    }
    return profile;
  }
  profile.mode = checkedMode(data.mode);
  if (profile.kind === 'acp-ws') {
    profile.endpoint = address(data.endpoint, true);
    if (data.cwd && (typeof data.cwd !== 'string' || !data.cwd.startsWith('/') || data.cwd.includes('\0')))
      throw new Error('Enter an absolute working directory on the remote host.');
    profile.cwd = data.cwd || '/';
    return profile;
  }
  if (profile.kind !== 'cli' || typeof data.command !== 'string' || !isAbsolute(data.command) || data.command.includes('\0'))
    throw new Error('Choose an ACP executable using its absolute path.');
  const args = data.args ?? [];
  if (!Array.isArray(args) || args.length > 128 || args.some(arg => typeof arg !== 'string' || arg.includes('\0')))
    throw new Error('Arguments must be a list of strings.');
  if (args.some(arg => /^--?(?:api[-_]?key|token|password|secret)(?:=|$)/i.test(arg)))
    throw new Error('Sign in with the CLI instead of saving credentials in arguments.');
  return {...profile,command:data.command,args};
}

function executable(command) {
  try {
    accessSync(command,constants.X_OK);
    return statSync(command).isFile();
  } catch { return false; }
}

function read(path, optional) {
  if (!path) return [];
  let raw;
  try { raw = readFileSync(path,'utf8'); }
  catch (error) { if (optional && error.code === 'ENOENT') return []; throw new Error('Cannot read the Werk profile file.'); }
  let data;
  try { data = JSON.parse(raw); } catch { throw new Error('Invalid JSON in the Werk profile file.'); }
  if (!Array.isArray(data)) throw new Error('Expected an array of Werk profiles.');
  return data.map(item => {
    const profile = validate(item);
    // Overrides live only in the private desktop profile, never in an
    // exported transcript, an external provider definition or HTTP input.
    if (optional && item.threadModes && profile.kind !== 'openai') {
      profile.threadModes = Object.fromEntries(Object.entries(item.threadModes).map(([key,value]) =>
        [checkedThread(key), checkedMode(value)]));
    }
    return profile;
  });
}

export function profileRegistry(builtins) {
  const path = process.env.WERK_ACP_CONFIG || join(homedir(), '.config', 'shadcn-cpp', 'werk-profiles.json');
  // Re-read on refresh/open so a running web host sees desktop changes too.
  function catalog() {
    const agents = Object.create(null);
    for (const [id, agent] of Object.entries(builtins)) agents[id] = {...agent,preset:true};
    for (const managed of [false,true]) {
      for (const p of read(managed ? path : process.env.WERK_ACP_PROFILES,managed)) {
        if (p.kind === 'preset') {
          if (!managed || !Object.hasOwn(builtins,p.id)) throw new Error('Unknown built-in ACP provider.');
          agents[p.id].mode = p.mode;
          agents[p.id].threadModes = p.threadModes;
          continue;
        }
        if (Object.hasOwn(agents,p.id)) throw new Error(`Duplicate provider ID: ${p.id}`);
        const cli = p.kind === 'cli' && executable(p.command) ? p.command : null;
        agents[p.id] = {...p,managed,cli};
      }
    }
    for (const [id,agent] of Object.entries(agents)) agent.id = id;
    return agents;
  }
  function manage(method, input) {
    const saved = read(path,true);
    let id;
    if (method === 'werk.addProfile') {
      id = `custom-${randomUUID()}`;
      const p = validate({...input,id});
      if (p.kind === 'preset') throw new Error('Choose a custom provider type.');
      if (p.kind === 'cli' && !executable(p.command)) throw new Error('Choose an existing executable file.');
      saved.push(p);
    } else if (method === 'werk.setProfileMode') {
      id = input.id;
      let existing = saved.find(p => p.id === id);
      if (!existing && Object.hasOwn(builtins,id)) {
        existing = {id,kind:'preset',mode:builtins[id].mode};
        saved.push(existing);
      }
      if (!existing || existing.kind === 'openai') throw new Error('This provider’s permission mode is managed outside Werk.');
      if (input.thread !== undefined) {
        const thread = checkedThread(input.thread);
        existing.threadModes ??= {};
        if (input.mode === '') delete existing.threadModes[thread];
        else existing.threadModes[thread] = checkedMode(input.mode);
        if (!Object.keys(existing.threadModes).length) delete existing.threadModes;
      } else existing.mode = checkedMode(input.mode);
    } else if (method === 'werk.removeProfile') {
      id = input.id;
      const index = saved.findIndex(p => p.id === id);
      if (index < 0) throw new Error('Only profiles created in Werk can be removed here.');
      saved.splice(index,1);
    } else throw new Error('Unsupported profile operation.');
    mkdirSync(dirname(path),{recursive:true,mode:0o700});
    const temp = `${path}.${randomUUID()}.tmp`;
    try {
      writeFileSync(temp,JSON.stringify(saved,null,2)+'\n',{mode:0o600,flag:'wx'});
      renameSync(temp,path);
    } catch {
      try { unlinkSync(temp); } catch { /* not created */ }
      throw new Error('Could not save the profile on this host.');
    }
    return id;
  }
  return {catalog,manage};
}
