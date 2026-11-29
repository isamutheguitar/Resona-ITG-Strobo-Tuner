// App-side companion.h implements this CC protocol on either USB or BT MIDI.
export const protocol = Object.freeze({version:1, channel:0, valueCC:20, queryCC:21});
export const encodeValue = value => [0xb0 | protocol.channel, protocol.valueCC, Math.round(Math.max(0,Math.min(1,value))*127)];
export const encodeQuery = () => [0xb0 | protocol.channel, protocol.queryCC, 0];
export function decodeValue(bytes) {
  return bytes.length===3 && bytes[0]===(0xb0|protocol.channel) && bytes[1]===protocol.valueCC ? bytes[2]/127 : null;
}
