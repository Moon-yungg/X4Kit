// What x4kit-host writes (host/linux/host_main.cpp): "J <bytes>\n<JSON>" and "B <number> <bytes>\n<bytes>", in whatever pieces they come
"use strict";
class FrameReader {
  constructor(message, bytes) {
    this.message = message;
    this.bytes = bytes;
    this.pieces = [];
    this.have = 0;
    this.head = null;
  }
  add(chunk) {
    this.pieces.push(chunk);
    this.have += chunk.length;
    for (;;) {
      if (!this.head) {
        // (a head is short: joined until its line's end is there)
        const start = this.pieces.length > 1 && this.pieces[0].length < 64 ? (this.pieces = [Buffer.concat(this.pieces)])[0] : this.pieces[0];
        const end = start ? start.indexOf(10) : -1;
        if (end < 0) {
          if (this.have > 64) throw new Error("bad frame");
          return;
        }
        const m = /^(?:J|B (\d+)) (\d+)$/.exec(start.toString("latin1", 0, end));
        if (!m) throw new Error("bad frame");
        this.head = { number: m[1], size: Number(m[2]) };
        this.pieces[0] = start.subarray(end + 1);
        this.have -= end + 1;
      }
      if (this.have < this.head.size) return;
      const all = this.pieces.length === 1 ? this.pieces[0] : Buffer.concat(this.pieces);
      const { number, size } = this.head, body = all.subarray(0, size);
      this.pieces = all.length > size ? [all.subarray(size)] : [];
      this.have -= size;
      this.head = null;
      if (number === undefined) this.message(body.toString("utf8"));
      else this.bytes(number, body);
    }
  }
}
module.exports = { FrameReader };
