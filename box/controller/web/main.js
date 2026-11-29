// Interface bindings. Customize this file independently of the other interface.
import {ControllerState} from '../shared/state.js';
import {openDevice} from '../shared/device.js';
import {target} from '../shared/target.js';
const state=new ControllerState(),slider=document.querySelector('#value'),output=document.querySelector('#readout'),status=document.querySelector('#status'),connect=document.querySelector('#connect');
function paintSlider() {
 slider.style.setProperty('--fill', `${Number(slider.value) / 127 * 100}%`);
}
slider.addEventListener('input', paintSlider);
state.addEventListener('change',()=>{slider.value=Math.round(state.value*127);paintSlider();output.textContent=Math.round(state.value*100)+'%';slider.disabled=!state.connected;});
let opening=false,device;
async function open(){
 if(opening||state.connected)return;opening=true;connect.disabled=true;status.textContent='Connecting…';
 try{device=await openDevice(target,b=>state.receive(b),()=>{state.disconnect();status.textContent='Disconnected';});state.transport=device;state.connected=true;state.update(state.value);await state.refresh();status.textContent=device.transport==='demo'?'Demo':'Connected · '+target.appVersion;}
 catch(e){state.disconnect();status.textContent=e.message;}
 finally{opening=false;connect.disabled=false;}
}
slider.addEventListener('change',async()=>{slider.disabled=true;try{await state.setValue(Number(slider.value)/127);status.textContent='Updated from App feedback';}catch(e){status.textContent=e.message;}finally{slider.disabled=!state.connected;slider.value=Math.round(state.value*127);paintSlider();}});
connect.onclick=open;
if(window.CreatorHost){connect.hidden=true;window.addEventListener('creatorstatechange',e=>{if(e.detail.connected)open();else{device?.close();state.disconnect();status.textContent='Connect your Box using the companion app.';}});window.creator.connection().then(s=>{if(s.connected)open();});}
if(new URLSearchParams(location.search).get('demo')==='1'){connect.hidden=true;open();}
