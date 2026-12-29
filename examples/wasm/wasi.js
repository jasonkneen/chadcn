// Zero-dependency WASI preview 1 runner for ftlc-wasm32-wasi modules (works in browser & Node.js).
// Programs see one preopened folder, "/", held in memory: enough to run a small program, and
// enough to run the ftlc compiler itself.
export class ExitSignal extends Error {
  constructor(code) {
    super(`WASI exit ${code}`);
    this.code = code;
  }
}

const SUCCESS = 0;
const BADF = 8;
const EXIST = 20;
const INVAL = 28;
const ISDIR = 31;
const NOENT = 44;
const NOSYS = 52;
const NOTDIR = 54;

const CHARACTER_DEVICE = 2;
const DIRECTORY = 3;
const REGULAR_FILE = 4;

const OPEN_CREATE = 1;
const OPEN_DIRECTORY = 2;
const OPEN_EXCLUSIVE = 4;
const OPEN_TRUNCATE = 8;
const APPEND = 1;

const encoder = new TextEncoder();
const decoder = new TextDecoder();

const normalize = (path) => {
  const parts = [];
  for (const part of path.split("/")) {
    if (part === "..") parts.pop();
    else if (part && part !== ".") parts.push(part);
  }
  return parts.join("/");
};

let nextInode = 1;

class MemoryFile {
  constructor(data = new Uint8Array()) {
    this.inode = nextInode++; // compilers tell headers apart by this for #pragma once
    this.data = data;
    this.size = data.length;
  }
  write(chunk, at) {
    const end = at + chunk.length;
    if (end > this.data.length) this.resize(Math.max(end, this.data.length * 2));
    this.data.set(chunk, at);
    this.size = Math.max(this.size, end);
  }
  resize(capacity) {
    const grown = new Uint8Array(capacity);
    grown.set(this.data.subarray(0, Math.min(this.size, capacity)));
    this.data = grown;
  }
  bytes() {
    return this.data.slice(0, this.size);
  }
}

function concat(chunks) {
  const out = new Uint8Array(chunks.reduce((total, chunk) => total + chunk.length, 0));
  let at = 0;
  for (const chunk of chunks) {
    out.set(chunk, at);
    at += chunk.length;
  }
  return out;
}

/**
 * Run a compiled WASI module to completion.
 * `files` maps paths to strings or byte arrays; the result's `file(path)` reads one back.
 */
export async function runWasiModule(compiledModule, args = [], { name = "shadcn_demo.wasm", files = {}, outputLimit = Infinity } = {}) {
  const encodedArgs = [name, ...args].map((s) => encoder.encode(s + "\0"));
  const output = { 1: [], 2: [] };
  let outputSize = 0;
  let memory = null;

  const tree = new Map([["", null]]); // path -> MemoryFile, or null for a folder
  const addFolders = (path) => {
    for (let at = path.indexOf("/"); at >= 0; at = path.indexOf("/", at + 1)) tree.set(path.slice(0, at), null);
  };
  for (const [path, content] of Object.entries(files)) {
    const key = normalize(path);
    addFolders(key);
    tree.set(key, new MemoryFile(typeof content === "string" ? encoder.encode(content) : content));
  }

  const open = new Map([[3, { path: "", file: null, at: 0 }]]);
  const nextFd = () => {
    let fd = 4;
    while (open.has(fd)) fd++;
    return fd;
  };

  const view = () => new DataView(memory.buffer);
  const bytes = () => new Uint8Array(memory.buffer);
  const pathAt = (fd, ptr, len) => {
    const base = open.get(fd);
    return base && normalize(`${base.path}/${decoder.decode(bytes().slice(ptr, ptr + len))}`);
  };
  const vectors = (ptr, count) => {
    const v = view();
    return Array.from({ length: count }, (_, i) =>
      bytes().subarray(v.getUint32(ptr + i * 8, true), v.getUint32(ptr + i * 8, true) + v.getUint32(ptr + i * 8 + 4, true)));
  };
  const writeStat = (ptr, type, file) => {
    bytes().fill(0, ptr, ptr + 64);
    view().setBigUint64(ptr + 8, BigInt(file?.inode ?? 0), true);
    view().setUint8(ptr + 16, type);
    view().setBigUint64(ptr + 24, 1n, true);
    view().setBigUint64(ptr + 32, BigInt(file?.size ?? 0), true);
  };
  const readInto = (file, at, iovs, count, donePtr) => {
    let done = 0;
    for (const target of vectors(iovs, count)) {
      const chunk = file.data.subarray(at + done, Math.min(file.size, at + done + target.length));
      target.set(chunk);
      done += chunk.length;
      if (chunk.length < target.length) break;
    }
    view().setUint32(donePtr, done, true);
    return done;
  };
  const writeFrom = (file, at, iovs, count, donePtr) => {
    let done = 0;
    for (const chunk of vectors(iovs, count)) {
      file.write(chunk, at + done);
      done += chunk.length;
    }
    view().setUint32(donePtr, done, true);
    return done;
  };

  const calls = {
    args_sizes_get(countPtr, sizePtr) {
      view().setUint32(countPtr, encodedArgs.length, true);
      view().setUint32(sizePtr, encodedArgs.reduce((total, arg) => total + arg.length, 0), true);
      return SUCCESS;
    },
    args_get(argvPtr, bufferPtr) {
      let at = bufferPtr;
      encodedArgs.forEach((arg, i) => {
        view().setUint32(argvPtr + i * 4, at, true);
        bytes().set(arg, at);
        at += arg.length;
      });
      return SUCCESS;
    },
    environ_sizes_get(countPtr, sizePtr) {
      view().setUint32(countPtr, 0, true);
      view().setUint32(sizePtr, 0, true);
      return SUCCESS;
    },
    environ_get: () => SUCCESS,

    fd_prestat_get(fd, ptr) {
      if (fd !== 3) return BADF;
      view().setUint32(ptr, 0, true);
      view().setUint32(ptr + 4, 1, true);
      return SUCCESS;
    },
    fd_prestat_dir_name(fd, ptr) {
      if (fd !== 3) return BADF;
      bytes()[ptr] = 47; // "/"
      return SUCCESS;
    },
    fd_fdstat_get(fd, ptr) {
      const entry = open.get(fd);
      if (!entry && fd > 2) return BADF;
      bytes().fill(0, ptr, ptr + 24);
      view().setUint8(ptr, !entry ? CHARACTER_DEVICE : entry.file ? REGULAR_FILE : DIRECTORY);
      view().setUint16(ptr + 2, entry?.append ? APPEND : 0, true);
      if (entry) {
        view().setBigUint64(ptr + 8, 0x1fffffffn, true);
        view().setBigUint64(ptr + 16, 0x1fffffffn, true);
      }
      return SUCCESS;
    },
    fd_fdstat_set_flags: () => SUCCESS,
    fd_filestat_get(fd, ptr) {
      const entry = open.get(fd);
      if (!entry && fd > 2) return BADF;
      writeStat(ptr, !entry ? CHARACTER_DEVICE : entry.file ? REGULAR_FILE : DIRECTORY, entry?.file);
      return SUCCESS;
    },
    fd_filestat_set_size(fd, size) {
      const file = open.get(fd)?.file;
      if (!file) return BADF;
      if (Number(size) > file.data.length) file.resize(Number(size));
      else file.data.fill(0, Number(size));
      file.size = Number(size);
      return SUCCESS;
    },
    fd_read(fd, iovs, count, donePtr) {
      if (fd === 0) {
        view().setUint32(donePtr, 0, true);
        return SUCCESS;
      }
      const entry = open.get(fd);
      if (!entry) return BADF;
      if (!entry.file) return ISDIR;
      entry.at += readInto(entry.file, entry.at, iovs, count, donePtr);
      return SUCCESS;
    },
    fd_pread(fd, iovs, count, offset, donePtr) {
      const file = open.get(fd)?.file;
      if (!file) return BADF;
      readInto(file, Number(offset), iovs, count, donePtr);
      return SUCCESS;
    },
    fd_write(fd, iovs, count, donePtr) {
      if (output[fd]) {
        let done = 0;
        for (const chunk of vectors(iovs, count)) {
          output[fd].push(chunk.slice());
          done += chunk.length;
        }
        outputSize += done;
        if (outputSize > outputLimit) throw new Error("The program printed too much output.");
        view().setUint32(donePtr, done, true);
        return SUCCESS;
      }
      const entry = open.get(fd);
      if (!entry?.file) return BADF;
      if (entry.append) entry.at = entry.file.size;
      entry.at += writeFrom(entry.file, entry.at, iovs, count, donePtr);
      return SUCCESS;
    },
    fd_pwrite(fd, iovs, count, offset, donePtr) {
      const file = open.get(fd)?.file;
      if (!file) return BADF;
      writeFrom(file, Number(offset), iovs, count, donePtr);
      return SUCCESS;
    },
    fd_seek(fd, offset, whence, resultPtr) {
      const entry = open.get(fd);
      if (!entry?.file) return BADF;
      const at = Number(offset) + [0, entry.at, entry.file.size][whence];
      if (at < 0) return INVAL;
      entry.at = at;
      view().setBigUint64(resultPtr, BigInt(at), true);
      return SUCCESS;
    },
    fd_close: (fd) => (open.delete(fd) || fd <= 2 ? SUCCESS : BADF),
    fd_renumber(from, to) {
      if (!open.has(from)) return BADF;
      open.set(to, open.get(from));
      open.delete(from);
      return SUCCESS;
    },
    fd_sync: () => SUCCESS,
    fd_readdir(fd, ptr, length, cookie, usedPtr) {
      const entry = open.get(fd);
      if (!entry) return BADF;
      if (entry.file) return NOTDIR;
      const prefix = entry.path ? `${entry.path}/` : "";
      const names = [...tree.keys()].filter((path) => path && path.startsWith(prefix) && !path.slice(prefix.length).includes("/"));
      let used = 0;
      for (let i = Number(cookie); i < names.length && used < length; i++) {
        const encoded = encoder.encode(names[i].slice(prefix.length));
        const record = new Uint8Array(24 + encoded.length);
        const fields = new DataView(record.buffer);
        fields.setBigUint64(0, BigInt(i + 1), true);
        fields.setUint32(16, encoded.length, true);
        fields.setUint8(20, tree.get(names[i]) ? REGULAR_FILE : DIRECTORY);
        record.set(encoded, 24);
        bytes().set(record.subarray(0, length - used), ptr + used);
        used = Math.min(length, used + record.length);
      }
      view().setUint32(usedPtr, used, true);
      return SUCCESS;
    },

    path_open(dir, _lookup, pathPtr, pathLen, flags, _rights, _inherited, fdFlags, fdPtr) {
      const path = pathAt(dir, pathPtr, pathLen);
      if (path === undefined) return BADF;
      let file = tree.get(path);
      if (file === undefined) {
        if (!(flags & OPEN_CREATE)) return NOENT;
        const slash = path.lastIndexOf("/");
        if (tree.get(path.slice(0, Math.max(0, slash))) !== null) return NOENT;
        tree.set(path, (file = new MemoryFile()));
      } else if ((flags & OPEN_CREATE) && (flags & OPEN_EXCLUSIVE)) {
        return EXIST;
      }
      if (file && (flags & OPEN_DIRECTORY)) return NOTDIR;
      if (file && (flags & OPEN_TRUNCATE)) file.size = 0;
      const fd = nextFd();
      open.set(fd, { path, file, at: 0, append: Boolean(fdFlags & APPEND) });
      view().setUint32(fdPtr, fd, true);
      return SUCCESS;
    },
    path_filestat_get(dir, _lookup, pathPtr, pathLen, ptr) {
      const file = tree.get(pathAt(dir, pathPtr, pathLen));
      if (file === undefined) return NOENT;
      writeStat(ptr, file ? REGULAR_FILE : DIRECTORY, file);
      return SUCCESS;
    },
    path_filestat_set_times: () => SUCCESS,
    path_create_directory(dir, pathPtr, pathLen) {
      const path = pathAt(dir, pathPtr, pathLen);
      if (tree.has(path)) return EXIST;
      tree.set(path, null);
      return SUCCESS;
    },
    path_unlink_file(dir, pathPtr, pathLen) {
      const path = pathAt(dir, pathPtr, pathLen);
      if (tree.get(path) === null) return ISDIR;
      return tree.delete(path) ? SUCCESS : NOENT;
    },
    path_remove_directory(dir, pathPtr, pathLen) {
      const path = pathAt(dir, pathPtr, pathLen);
      if (tree.get(path)) return NOTDIR;
      return tree.delete(path) ? SUCCESS : NOENT;
    },
    path_rename(dir, fromPtr, fromLen, toDir, toPtr, toLen) {
      const from = pathAt(dir, fromPtr, fromLen);
      if (!tree.has(from)) return NOENT;
      tree.set(pathAt(toDir, toPtr, toLen), tree.get(from));
      tree.delete(from);
      return SUCCESS;
    },
    path_readlink: () => INVAL,

    clock_time_get(id, _precision, ptr) {
      view().setBigUint64(ptr, BigInt(Math.round((id === 0 ? Date.now() : performance.now()) * 1e6)), true);
      return SUCCESS;
    },
    random_get(ptr, length) {
      for (let at = 0; at < length; at += 65536) {
        crypto.getRandomValues(bytes().subarray(ptr + at, ptr + Math.min(length, at + 65536)));
      }
      return SUCCESS;
    },
    sched_yield: () => SUCCESS,
    poll_oneoff: () => NOSYS,
    proc_exit(code) {
      throw new ExitSignal(code);
    },
  };

  const started = performance.now();
  const instance = await WebAssembly.instantiate(compiledModule, { wasi_snapshot_preview1: calls });
  memory = instance.exports.memory;
  let exitCode = 0;
  try {
    instance.exports._start();
  } catch (error) {
    if (!(error instanceof ExitSignal)) throw error;
    exitCode = error.code;
  }

  return {
    exitCode,
    stdout: decoder.decode(concat(output[1])),
    stderr: decoder.decode(concat(output[2])),
    durationMs: performance.now() - started,
    file: (path) => tree.get(normalize(path))?.bytes(),
  };
}
