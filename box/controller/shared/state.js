import {decodeValue,encodeValue,encodeQuery} from './protocol.js';
// Device feedback updates UI state; it never creates an outgoing feedback loop.
export class ControllerState extends EventTarget {
  value=0; connected=false; transport=null; pending=null;
  update(value){this.value=value;this.dispatchEvent(new Event('change'));}
  receive(bytes){const value=decodeValue(bytes);if(value==null)return;this.update(value);this.pending?.resolve(value);this.pending=null;}
  async setValue(value){
    if(!this.connected)throw Error('Connect your App first.');
    if(this.pending)throw Error('Waiting for device feedback.');
    const ack=new Promise((resolve,reject)=>{const timer=setTimeout(()=>{this.pending=null;reject(Error('No response from the App. Check that the matching App and controller versions are installed.'));},3000);this.pending={resolve:v=>{clearTimeout(timer);resolve(v);},reject:e=>{clearTimeout(timer);reject(e);}};});
    try{await this.transport.send(encodeValue(value));}catch(e){this.pending?.reject(e);this.pending=null;}
    return ack;
  }
  async refresh(){if(this.connected)await this.transport.send(encodeQuery());}
  disconnect(){this.pending?.reject(Error('Device disconnected'));this.pending=null;this.connected=false;this.transport=null;this.dispatchEvent(new Event('change'));}
}
