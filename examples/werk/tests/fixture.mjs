// SPDX-License-Identifier: MIT
// Deterministic ACP process for the integration check. No filesystem, shell or network tools.
import { createInterface } from 'node:readline';
const options = [
  {id:'mode', category:'mode', type:'select', name:'Permissions', currentValue:'read-only', options:[{name:'Read only',value:'read-only'},{name:'Plan',value:'plan'},{name:'Ask first',value:'ask'}]},
  {id:'model', category:'model', type:'select', name:'Model', currentValue:'relay-mini', options:[{name:'Test models',group:'sample',options:[
    {name:'Relay Mini',value:'relay-mini',contextWindow:128000},{name:'Relay Pro',value:'relay-pro',contextWindow:1050000}
  ]}]},
  {id:'effort',category:'thought_level',type:'select',name:'Reasoning',currentValue:'low',options:[{name:'Low',value:'low'},{name:'High',value:'high'}]},
];
// Like `agent acp`, this variant exposes models and effort but no permission selector.
const configOptions = process.argv.includes('--no-modes') ? options.slice(1) : options;
const send = message => console.log(JSON.stringify({jsonrpc:'2.0',...message}));
const update = update => send({method:'session/update',params:{sessionId:'fixture',update}});
const say = text => update({sessionUpdate:'agent_message_chunk',content:{type:'text',text}});
let pending, previousMode;
for await (const line of createInterface({input:process.stdin})) {
  const {id,method,params,result} = JSON.parse(line);
  const reply = result => send({id,result});
  switch (method) {
    case 'initialize': reply({protocolVersion:1,agentCapabilities:{}}); break;
    case 'session/new':
      if (params._meta?.claudeCode || process.env.INITIAL_AGENT_MODE) {
        const isClaude=Boolean(params._meta?.claudeCode);
        const choices=isClaude ? ['default','acceptEdits','plan','auto','bypassPermissions']
                               : ['read-only','workspace-write','agent','agent-full-access'];
        options[0].currentValue=choices[0];
        options[0].options=choices.map(value=>({name:value,value}));
        if (!isClaude) options.push({id:'collaboration_mode',category:'collaboration_mode',type:'select',currentValue:'default',
            options:[{name:'Default',value:'default'},{name:'Plan',value:'plan'}]});
      } else if (process.env.WERK_FIXTURE_BUILD==='1') {
        options[0].options=['plan','build'].map(value=>({name:value,value}));
        options[0].currentValue='plan';
      }
      if (params.cwd!==process.cwd()) send({id,error:{code:-32602,message:'Workspace directory does not match process'}});
      else reply({sessionId:'fixture',configOptions});
      break;
    case 'session/set_config_option': {
      const o = configOptions.find(o=>o.id===params.configId);
      if (o?.category==='mode' && !o.options.some(c=>c.value===params.value))
        send({id,error:{code:-32602,message:'Unsupported permission'}});
      else if (o?.category==='mode' && params.value===process.env.WERK_FIXTURE_REJECT_MODE) reply({configOptions});
      else if (!o || params.value === 'reject') send({id,error:{code:-32602,message:'Unsupported model'}});
      else { o.currentValue=params.value; reply({configOptions}); }
      break;
    }
    case 'session/prompt': {
      const text=params.prompt[0].text;
      if (text.startsWith('Werk theme edit\n')) {
        if (text.includes('wait for cancellation')) { pending=id; break; }
        if (text.includes('return invalid CSS')) say(':root { --color-surface: nope; }');
        else if (options[1].currentValue==='relay-mini' && text.includes('warmer accent') && text.includes('--color-primary:')) {
          say('```css\n:root { --color-pri');
          say('mary: #ff7733; }\n```');
        } else say('Wrong model or missing request or draft');
        reply({stopReason:'end_turn'});
        break;
      }
      if (text==='report-mode' || text==='report-change') {
        const mode = options[0].currentValue + (options[3] ? '/' + options[3].currentValue : '');
        say(text==='report-mode' ? mode : previousMode+' -> '+mode);
        previousMode=mode;
        reply({stopReason:'end_turn'});
        break;
      }
      if (text==='wait') { pending=id; break; }
      if (text==='permission' || text.startsWith('request-')) {
        pending=id;
        const kind=text.startsWith('request-') ? text.slice('request-'.length) : 'other';
        send({id:'permit',method:'session/request_permission',params:{sessionId:'fixture',toolCall:{toolCallId:'tool',kind,title:'Preview a change'},options:[{optionId:'yes',kind:'allow_once',name:'Allow once'},{optionId:'no',kind:'reject_once',name:'Reject'}]}});
        break;
      }
      if (text.includes('Werk C++ artifact') && text.includes('print the sum')) {
        say('Here is the sum.\n\n``');
        say('`cpp sum.cpp\n#include <shadcn/artifact.hpp>\n#include <string>\n');
        say('int main() { using namespace shadcn::artifact; render(card("Totals", "", badge(std::to_string(19 + 23)))); }\n`');
        say('`');
        say('`');
        say('\n\nEdit the numbers to try another sum.');
        // No message boundary or end_turn until the test sees the rendered view and stops us.
        pending=id;
        break;
      }
      if (text === 'manual blocks') {
        say('First.\n```cpp\nint main() {}\n```');
        update({sessionUpdate:'tool_call',toolCallId:'between',title:'Between cards',status:'completed'});
        say('Second.\n~~~C++23\n#include <print>\nint main() { std::print("manual"); }\n~~');
        say('~\n\nDone.');
      } else {
        say('Received ');
        say(`${options[1].currentValue} · ${options[2].currentValue}: ${text}`);
      }
      reply({stopReason:'end_turn',usage:{inputTokens:18,outputTokens:9}});
      break;
    }
    case 'session/cancel': send({id:pending,result:{stopReason:'cancelled'}}); break;
    default:
      if (id==='permit' && ['yes','no'].includes(result?.outcome?.optionId)) send({id:pending,result:{stopReason:'end_turn'}});
      else send({id,error:{code:-32601,message:'Unsupported'}});
  }
}
