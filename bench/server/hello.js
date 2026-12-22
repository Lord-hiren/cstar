// bench/server/hello.js — the Node.js side of bench/run-server.sh (Phase 19): node:http only, the routes of
// hello.cst (GET /plain, GET /json, POST /echo/<id>), JSON bodies from JSON.stringify (compact separators);
// writes its free port to the file argv[2]; GET /stop ends it.
'use strict';
const http = require('node:http');
const fs = require('node:fs');

const portFile = process.argv[2];
const PLAIN = 'Hello, World!';
const PLAIN_HEADERS = { 'Content-Type': 'text/plain; charset=utf-8', 'Content-Length': Buffer.byteLength(PLAIN) };

function sendJson(res, value) {
  const body = JSON.stringify(value);
  res.writeHead(200, { 'Content-Type': 'application/json', 'Content-Length': Buffer.byteLength(body) });
  res.end(body);
}

const server = http.createServer((req, res) => {
  const url = req.url;
  if (req.method === 'GET' && url === '/plain') {
    res.writeHead(200, PLAIN_HEADERS);
    res.end(PLAIN);
  } else if (req.method === 'GET' && url === '/json') {
    sendJson(res, { message: 'Hello, World!', id: 1 });
  } else if (req.method === 'POST' && url.startsWith('/echo/')) {
    const chunks = [];
    req.on('data', (chunk) => chunks.push(chunk));
    req.on('end', () => {
      let got;
      try {
        got = JSON.parse(Buffer.concat(chunks).toString('utf8'));
      } catch (e) {
        res.writeHead(400, { 'Content-Type': 'text/plain; charset=utf-8' });
        res.end('Bad Request');
        return;
      }
      sendJson(res, { id: Number(url.slice('/echo/'.length)), got });
    });
  } else if (req.method === 'GET' && url === '/stop') {
    res.end('stopping', () => process.exit(0));
  } else {
    res.writeHead(404, { 'Content-Type': 'text/plain; charset=utf-8' });
    res.end('Not Found');
  }
});

server.listen(0, '127.0.0.1', () => {
  fs.writeFileSync(portFile, server.address().port + '\n');
});
