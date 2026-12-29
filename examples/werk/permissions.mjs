// SPDX-License-Identifier: MIT
// A Werk value describes a choice in the UI. Only the binding returned from
// this session's ACP catalog can be sent to the adapter.
const acpMode = 'https://agentclientprotocol.com/protocol/session-modes#';
const labels = {
  plan: ['Plan', 'Plan before changing files.'],
  'accept-writes': ['Accept writes', 'Allow edits. Commands may still ask.'],
  yolo: ['YOLO', 'Skip approval prompts where allowed.'],
  default: ['Ask first', 'Use the provider’s usual prompts.'],
  ask: ['Ask first', 'Ask before changes and commands.'],
  'read-only': ['Read only', 'Require approval before writing files.'],
  auto: ['Auto', 'Let the provider review risky actions.'],
  'agent-managed': ['Agent managed', 'The agent controls tool access. Werk cannot enforce approvals.'],
};
const aliases = new Map([
  ['acceptEdits','accept-writes'], ['autoEdit','accept-writes'], ['auto-edit','accept-writes'],
  ['auto_edit','accept-writes'], ['workspace-write','accept-writes'],
  ['bypassPermissions','yolo'], ['agent-full-access','yolo'], ['danger-full-access','yolo'],
  [acpMode+'plan','plan'],
]);

// Ordered hints for the first connection, before session/new. These never
// authorize a mode. After discovery the adapter's catalog replaces them.
const presets = {
  claude: ['default','acceptEdits','plan','auto','bypassPermissions'],
  codex: ['read-only','workspace-write','agent','agent-full-access'],
  gemini: ['default','autoEdit','plan','yolo'],
  qwen: ['default','auto-edit','plan','auto','yolo'],
  opencode: ['plan','build'],
  copilot: [acpMode+'plan',acpMode+'agent',acpMode+'autopilot'],
};
const order = ['plan','accept-writes','yolo','default','ask','read-only','auto'];

// Agent-managed is a host opt-in for model-only agents. No remote option
// can opt a session into it. Unknown identifiers are always namespaced.
function choiceId(raw) {
  return aliases.get(raw) ?? (order.includes(raw) || raw === 'agent' ? raw : 'native:'+raw);
}
export function checkedMode(value) {
  if (value === 'agent-managed' || order.includes(value) || value === 'agent' || aliases.has(value))
    return aliases.get(value) ?? value;
  if (typeof value === 'string' && /^native:[^\x00-\x1f\x7f]{1,200}$/u.test(value)) return value;
  throw new Error('Choose an advertised provider permission.');
}

function optionsOf(option) {
  return (option?.options ?? []).flatMap(o => o.options ?? [o])
    .filter(o => typeof o.value === 'string' && o.value.length && o.value.length <= 200 &&
      !/[\x00-\x1f\x7f]/u.test(o.value) && o.value !== 'agent-managed');
}

export function permissionModes(id, config) {
  const mode = config?.find(o => o.category === 'mode');
  const collaboration = id === 'codex' && config?.find(o => o.category === 'collaboration_mode');
  const copilot = id === 'copilot' && config?.find(o => o.id === 'allow_all' && o.category === 'permissions');
  const approvalValues = config ? optionsOf(copilot).map(o => o.value) : ['off','on','auto'];
  const hints = Object.hasOwn(presets,id) ? presets[id] : order.filter(o => o !== 'ask');
  const raw = config ? optionsOf(mode) : hints.map(value => ({value}));
  // A provider with no list can confirm its current mode only.
  if (mode?.currentValue && !raw.length) raw.push(...optionsOf({options:[{value:mode.currentValue}]}));
  const choices = [];
  const advertised = new Set(raw.map(o => choiceId(o.value)));
  for (const option of raw) {
    const native = option.value;
    let value = choiceId(native);
    if (choices.some(c => c.native === native && c.value === value)) continue;
    if (choices.some(c => c.value === value)) value = 'native:'+native;
    const label = labels[value];
    const short = native.startsWith(acpMode) ? native.slice(acpMode.length) : native;
    const name = short.charAt(0).toUpperCase() + short.slice(1);
    const choice = {value,native,label:label?.[0] || option.name || name,
      description:label?.[1] || option.description || 'Provider-specific mode.',
      danger:value === 'yolo' || short === 'autopilot'};
    if (id === 'codex') {
      if (native === 'workspace-write') choice.description = 'Allow edits inside the workspace.';
      if (native === 'agent') {
        choice.label = 'Auto review';
        choice.description = 'Codex reviews actions and flags risks.';
      }
      if (native === 'agent-full-access') choice.description = 'Full file and network access. No prompts.';
      if (native === 'read-only' && !advertised.has('plan') &&
          (!config || optionsOf(collaboration).some(o => o.value === 'plan'))) {
        choices.push({value:'plan',native,collaboration:'plan',label:'Plan',
          description:'Plan with read-only workspace access.',danger:false});
      }
      if (optionsOf(collaboration).some(o => o.value === 'default')) choice.collaboration = 'default';
    }
    // Copilot separates its conversational mode from approval of tool,
    // path and URL requests. Autopilot also changes how long the agent runs.
    const copilotAgent = id === 'copilot' && native === acpMode+'agent' && approvalValues.includes('off');
    if (id === 'copilot' && approvalValues.includes('off')) {
      if (native === acpMode+'plan' || copilotAgent) choice.allowAll = 'off';
      if (copilotAgent) {
        choice.label = 'Agent · Ask first';
        choice.description = 'Ask before tools, paths and URLs.';
        if (approvalValues.includes('on') && !advertised.has('yolo'))
          choices.push({value:'yolo',native,allowAll:'on',label:'YOLO',danger:true,
            description:'Allow all tools, paths and URLs.'});
        if (approvalValues.includes('auto') && !advertised.has('auto'))
          choices.push({value:'auto',native,allowAll:'auto',label:'Assisted',danger:false,
            description:'Copilot reviews requests and flags risks.'});
      }
      if (native === acpMode+'autopilot' && approvalValues.includes('on')) choice.allowAll = 'on';
    }
    // Only these local integrations use one-time ACP approvals. The native
    // agent's own restrictions still apply. Never infer a policy from a label.
    const build = id === 'opencode' && native === 'build';
    if ((build || copilotAgent) && !advertised.has('accept-writes')) {
      choices.push({value:'accept-writes',native,once:'edit',...(copilotAgent && {allowAll:'off'}),
        label:'Accept writes',description:'Werk approves file edit requests only.',danger:false});
    }
    if (build && !advertised.has('yolo')) {
      choices.push({value:'yolo',native,once:'all',label:'YOLO',danger:true,
        description:'Werk approves one-time tool requests.'});
    }
    choices.push(choice);
  }
  const rank = c => order.includes(c.value) ? order.indexOf(c.value) : order.length;
  return choices.sort((a,b) => rank(a)-rank(b));
}

export function resolvePermission(id, requested, config) {
  const choices = permissionModes(id,config);
  const mode = config.find(o => o.category === 'mode');
  if (!mode) {
    if (requested === 'agent-managed') return {value:requested};
    throw Object.assign(new Error('This agent has no ACP permission setting. Use agent settings only if you trust its tool policy.'),
      {code:'ACP_NO_MODE'});
  }
  if (requested === 'agent-managed')
    throw new Error('This agent exposes ACP modes. Select one of its advertised permissions.');
  const choice = choices.find(o => o.value === requested);
  if (!choice) throw Object.assign(new Error('The provider does not offer this permission. Available: '+
    (choices.map(o => o.label).join(', ') || 'none') + '.'), {permissionModes:choices});
  return choice;
}

export function confirmed(options, binding) {
  const mode = options.find(o => o.category === 'mode');
  if (binding?.value === 'agent-managed') return !mode;
  if (!binding?.native || mode?.currentValue !== binding.native) return false;
  if (binding.allowAll && !options.some(o => o.category === 'permissions' &&
      o.id === 'allow_all' && o.currentValue === binding.allowAll)) return false;
  return !binding.collaboration ||
    options.some(o => o.category === 'collaboration_mode' && o.currentValue === binding.collaboration);
}

// Never accept "always", ambiguous option IDs, or untyped edits. The binding
// comes from the host's resolver, not from the request or a client preference.
export function oneTimeApproval(binding, request) {
  if (binding?.once !== 'all' && !(binding?.once === 'edit' && request.toolCall?.kind === 'edit'))
    return;
  const candidates = request.options.filter(o => o?.kind === 'allow_once');
  if (candidates.length !== 1) return;
  const id = candidates[0].optionId;
  if (typeof id === 'string' && id && request.options.filter(o => o?.optionId === id).length === 1) return id;
}
