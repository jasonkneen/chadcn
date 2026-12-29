// SPDX-License-Identifier: MIT
// Local subset of Werk apps/server/src/http.ts and host settings-handlers.ts.
// Only the local operator chooses executables. The web and Qt clients send IDs.
export { cliPresets, profileRegistry, checkedThread } from './profiles.mjs';
export { checkedMode, permissionModes, resolvePermission, confirmed, oneTimeApproval } from './permissions.mjs';
export { EndpointSession } from './endpoint.mjs';
export { WerkLoop } from './werk-loop.mjs';

// Same call envelope as Werk: transport errors are HTTP errors, individual
// handler failures are {ok:false,error}. Probing never sends a prompt.
export async function dispatch(body, list, open) {
  const {name, args} = body ?? {};
  if (typeof name !== 'string' || !Array.isArray(args))
    throw Object.assign(new Error('Expected {name, args}.'), {status:400});
  try {
    if (name === 'getProviders' && !args.length) return {ok:true, value:list()};
    if ((name === 'testCredential' || name === 'discoverCredentialModels') && args.length === 1 && typeof args[0] === 'string') {
      const agent = list().agents.find(p => p.id === args[0]);
      if (!agent) throw new Error('Select a provider.');
      if (agent.problem) throw new Error(agent.problem);
      const session = await open(agent.id, () => {});
      try {
        const models = session.configOptions.find(option => option.category === 'model');
        if (!models) throw new Error('This agent does not expose model selection.');
        return {ok:true, value:name === 'testCredential' ? {connected:true} : session.configOptions};
      } finally { session.close(); }
    }
    throw new Error('This host call is not supported.');
  } catch (error) { return {ok:false,error:error.message}; }
}

// ACP's earlier session/new form returned separate models and modes. Normalize
// both into the same configuration shape without inventing a model list.
export function sessionOptions(created) {
  const options = (created.configOptions ?? []).map(o => {
    if (!o.category && ['mode','model','thought_level'].includes(o.id)) return {...o,category:o.id};
    return o;
  });
  if (!options.some(o => o.category === 'model') && created.models?.availableModels) {
    options.push({id:'werk-legacy-model',category:'model',type:'select',name:'Model',
      currentValue:created.models.currentModelId,
      options:created.models.availableModels.map(m => ({...m,value:m.modelId,name:m.name || m.modelId}))});
  }
  if (!options.some(o => o.category === 'mode') && created.modes?.availableModes) {
    options.push({id:'werk-legacy-mode',category:'mode',type:'select',name:'Mode',
      currentValue:created.modes.currentModeId,
      options:created.modes.availableModes.map(m => ({...m,value:m.id,name:m.name || m.id}))});
  }
  return options;
}

// Older agents can expose a legacy permissions mode alongside modern model
// options. A model change replaces only the modern list, not that legacy mode.
export function updatedOptions(current, options) {
  const next = sessionOptions({configOptions:options});
  for (const old of current) if (old.id.startsWith('werk-legacy-') && !next.some(o => o.category === old.category)) next.push(old);
  return next;
}
