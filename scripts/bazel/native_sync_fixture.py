#!/usr/bin/env python3
"""An owned loopback Sync API fixture for live iOS bridge qualification."""

from contextlib import contextmanager
from datetime import datetime, timezone
import gzip
import hashlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
from pathlib import Path
import subprocess
import threading
import time
from urllib.parse import parse_qs, urlsplit
import uuid
import zlib


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def rfc3339_now():
    return datetime.now(timezone.utc).strftime('%Y-%m-%dT%H:%M:%S.%fZ')


def require(condition, message):
    if not condition:
        raise ValueError(message)


class NativeSyncFixture:
    """Serve live Sync API routes and retain verifiable evidence for adapter tests."""

    def __init__(self, root, output):
        self.root = Path(root)
        self.output = Path(output)
        pins = json.loads((self.root / 'NATIVE-PINS.json').read_bytes())
        self.lock = threading.RLock()
        self.stop_event = threading.Event()
        self.ledger = {'nativePins': pins, 'cases': [], 'requests': [], 'violations': []}
        self.active = None

    def save(self):
        temporary = self.output / 'ledger.tmp'
        temporary.write_text(json.dumps(self.ledger, indent=2) + '\n')
        temporary.replace(self.output / 'ledger.json')

    def _facts(self, case, now):
        return {
            'revision': case['revision'],
            'properties': {},
            'access': {
                'pro': {'ends': None, 'changed': now},
                'credits': {'ends': None, 'changed': now, 'balance': case['balance'], 'unlimited': False},
            },
            'assignments': {},
        }

    def _published(self):
        return {'tag': 'pub_unreal_sync_1', 'experiences': [], 'counted_events': []}

    def register(self, body):
        if self.active is not None:
            raise ValueError('Finish native shutdown before registering another Sync case')
        api_key = body.get('apiKey')
        customer = body.get('customerId')
        if not isinstance(api_key, str) or not api_key.startswith('pk_test_unreal_sync_'):
            raise ValueError('Invalid Sync test API key')
        if not isinstance(customer, str) or not customer.startswith('unreal-sync-'):
            raise ValueError('Invalid Sync test customer ID')
        if any(case['apiKey'] == api_key for case in self.ledger['cases']):
            raise ValueError('Every Sync case must use a fresh API key')
        case = {
            'apiKey': api_key,
            'customerId': customer,
            'registeredAt': time.time(),
            'revision': 1,
            'balance': 20,
            'takenByInstall': {},
            'personByInstall': {},
            'operations': {},
            'syncs': [],
            'spends': [],
            'events': [],
            'finishedAt': None,
            'teardownCompleted': False,
            'observation': None,
            'failure': None,
        }
        self.ledger['cases'].append(case)
        self.active = case
        self.save()
        return {'status': 'registered'}

    def status(self, api_key):
        case = next(case for case in self.ledger['cases'] if case['apiKey'] == api_key)
        return {
            'syncs': case['syncs'],
            'spends': case['spends'],
            'events': case['events'],
            'violations': self.ledger['violations'],
        }

    def _extract_api_key(self, body, headers, query):
        if isinstance(body, dict) and isinstance(body.get('key'), str) and body['key']:
            return body['key']
        if isinstance(body, dict) and isinstance(body.get('apiKey'), str) and body['apiKey']:
            return body['apiKey']
        auth = headers.get('Authorization', '')
        if auth.startswith('Bearer '):
            return auth.removeprefix('Bearer ').strip()
        if 'key' in query and query['key']:
            return query['key'][0]
        return None

    def handle_get(self, path, query, headers):
        if path == '/sync-test/status':
            return 200, self.status(query['apiKey'][0]), {}
        case = self.active
        api_key = self._extract_api_key(None, headers, query)
        if case is None or api_key != case['apiKey']:
            raise ValueError('Native GET request must carry the active fresh case API key')
        if path == '/v1/published':
            return 200, self._published(), {'ETag': '"pub_unreal_sync_1"'}
        if path == '/v1/wait':
            return 'wait', None, {}
        raise ValueError('Unexpected native GET route: ' + path)

    def handle_post(self, path, raw, encoding, headers):
        if encoding not in (None, 'gzip'):
            raise ValueError('Unsupported native content encoding')
        decoded = gzip.decompress(raw) if encoding == 'gzip' else raw
        body = json.loads(decoded)
        if not isinstance(body, dict):
            raise ValueError('Expected native JSON object')
        if path == '/sync-test/register':
            return 200, self.register(body), {}
        api_key = self._extract_api_key(body, headers, {})
        case = self.active
        if case is None or api_key != case['apiKey']:
            raise ValueError('Native POST request must carry the active fresh case API key')
        now = rfc3339_now()
        request = {
            'path': path,
            'apiKey': api_key,
            'receivedAt': time.time(),
            'wireSha256': sha256(raw),
            'decodedSha256': sha256(decoded),
            'contentEncoding': encoding,
        }
        if path == '/v1/sync':
            install = body.get('install')
            if not isinstance(install, str) or not install:
                raise ValueError('/v1/sync must carry install')
            person = body.get('person')
            if not isinstance(person, dict) or not isinstance(person.get('id'), str) or not person['id']:
                raise ValueError('/v1/sync must carry person.id')
            items = body.get('items', [])
            if not isinstance(items, list):
                raise ValueError('/v1/sync items must be a list')
            resolved_id = case['personByInstall'].get(install, person['id'])
            for item in items:
                if isinstance(item, dict) and item.get('kind') in ('identify', 'reset'):
                    target_id = item.get('id')
                    if isinstance(target_id, str) and target_id:
                        resolved_id = target_id
            case['personByInstall'][install] = resolved_id
            previous_taken = case['takenByInstall'].get(install, 0)
            last_n = max(
                (item['n'] for item in items if isinstance(item, dict) and isinstance(item.get('n'), int)),
                default=previous_taken,
            )
            taken = max(previous_taken, last_n)
            case['takenByInstall'][install] = taken
            case['syncs'].append({
                'install': install,
                'person': person,
                'resolvedId': resolved_id,
                'itemCount': len(items),
                'taken': taken,
            })
            response = {
                'taken': taken,
                'now': now,
                'id': resolved_id,
                'revision': case['revision'],
                'published': self._published(),
                'facts': self._facts(case, now),
            }
        elif path == '/v1/spend':
            feature = body.get('feature')
            amount = body.get('amount')
            operation = body.get('operation')
            if not isinstance(feature, str) or not feature or type(amount) is not int or amount <= 0 or not isinstance(operation, str) or not operation:
                raise ValueError('/v1/spend requires feature, positive integer amount, and operation')
            if operation in case['operations']:
                cached = dict(case['operations'][operation])
                cached['now'] = now
                cached['facts'] = self._facts(case, now)
                response = cached
            elif feature != 'credits' or amount > case['balance']:
                response = {
                    'now': now,
                    'operation': operation,
                    'feature': feature,
                    'amount': amount,
                    'spent': False,
                    'reason': 'not_enough',
                    'balance': case['balance'],
                    'unlimited': False,
                    'facts': self._facts(case, now),
                }
                case['operations'][operation] = dict(response)
            else:
                case['balance'] -= amount
                case['revision'] += 1
                response = {
                    'now': now,
                    'operation': operation,
                    'feature': feature,
                    'amount': amount,
                    'spent': True,
                    'reason': None,
                    'balance': case['balance'],
                    'unlimited': False,
                    'facts': self._facts(case, now),
                }
                case['operations'][operation] = dict(response)
            case['spends'].append({'feature': feature, 'amount': amount, 'operation': operation, 'spent': response['spent'], 'balance': response['balance']})
        elif path == '/v1/events':
            if encoding != 'gzip':
                raise ValueError('/v1/events must use gzip Content-Encoding')
            events = body.get('events')
            if not isinstance(events, list) or not events or not all(
                isinstance(event, dict)
                and isinstance(event.get('id'), str) and event['id']
                and isinstance(event.get('event'), str) and event['event']
                and isinstance(event.get('distinct_id'), str) and event['distinct_id']
                for event in events
            ):
                raise ValueError('/v1/events must carry non-empty valid events')
            case['events'].extend(events)
            response = {'accepted': len(events), 'now': now}
        elif path == '/sync-test/finish':
            if type(body.get('teardownCompleted')) is not bool:
                raise ValueError('Report an explicit Boolean native teardown result')
            case.update(
                finishedAt=time.time(),
                teardownCompleted=body['teardownCompleted'],
                observation=body.get('observation'),
                failure=body.get('failure'),
            )
            self.active = None
            response = {'status': 'retained'}
        else:
            raise ValueError('Unexpected native POST route: ' + path)
        self.ledger['requests'].append(request)
        self.save()
        return 200, response, {}

    def verify(self):
        require(not self.ledger['violations'], 'Sync fixture transport violations were recorded: ' + str(self.ledger['violations']))
        require(self.active is None, 'A Sync adapter session did not finish')
        require(len(self.ledger['cases']) == 1, 'Expected exactly one executed Sync bridge case; cached tests do not qualify')
        case = self.ledger['cases'][0]
        require(case['teardownCompleted'] is True and case['failure'] is None,
                'Native Sync adapter test or shutdown failed: ' + str(case.get('failure')))
        require(any(row['resolvedId'] == case['customerId'] for row in case['syncs']),
                'Identified customer never synced through /v1/sync')
        require(len(case['spends']) >= 3, 'Expected debit, replay, and denied spend requests')
        require(case['balance'] == 16, 'Expected authoritative balance 16 after debit + idempotent replay + denial')
        require(any(event['event'] == 'unreal_sync_probe' and event['distinct_id'] == case['customerId'] for event in case['events']),
                'Expected gzipped /v1/events delivery for unreal_sync_probe')
        observation = case['observation'] or {}
        require(isinstance(observation.get('nativeVersion'), str) and bool(observation['nativeVersion']),
                'Native SDK version must be observed from configure reply')
        return [{
            'status': 'PASS',
            'syncRequests': len(case['syncs']),
            'spendRequests': len(case['spends']),
            'eventsDelivered': len(case['events']),
            'finalBalance': case['balance'],
            'teardownCompleted': True,
        }]

    def server(self):
        fixture = self

        class Handler(BaseHTTPRequestHandler):
            def log_message(self, *unused):
                pass

            def answer(self, status, body, headers=None):
                data = body if isinstance(body, bytes) else json.dumps(body).encode()
                try:
                    self.send_response(status)
                    self.send_header('Content-Type', 'application/json')
                    self.send_header('Content-Length', str(len(data)))
                    for key, value in (headers or {}).items():
                        self.send_header(key, value)
                    self.end_headers()
                    self.wfile.write(data)
                    self.wfile.flush()
                except (BrokenPipeError, ConnectionResetError):
                    pass

            def do_GET(self):
                url = urlsplit(self.path)
                query = parse_qs(url.query)
                with fixture.lock:
                    try:
                        status, body, headers = fixture.handle_get(url.path, query, self.headers)
                    except (ValueError, KeyError, StopIteration) as error:
                        fixture.ledger['violations'].append(str(error))
                        fixture.save()
                        status, body, headers = 400, {'error': str(error)}, {}
                if status == 'wait':
                    fixture.stop_event.wait(0.4)
                    self.answer(200, {'changed': False})
                    return
                self.answer(status, body, headers)

            def do_POST(self):
                try:
                    raw = self.rfile.read(int(self.headers.get('Content-Length', '0')))
                except (BrokenPipeError, ConnectionResetError):
                    return
                with fixture.lock:
                    try:
                        status, body, headers = fixture.handle_post(
                            urlsplit(self.path).path,
                            raw,
                            self.headers.get('Content-Encoding'),
                            self.headers,
                        )
                    except (ValueError, KeyError, gzip.BadGzipFile, zlib.error, EOFError) as error:
                        fixture.ledger['violations'].append(str(error))
                        fixture.save()
                        status, body, headers = 400, {'error': str(error)}, {}
                self.answer(status, body, headers)

        return ThreadingHTTPServer(('127.0.0.1', 0), Handler)


@contextmanager
def native_sync_fixture(root, sdk, artifact_manifest=None):
    """Run an isolated loopback Sync server and retain verifiable evidence."""
    root = Path(root)
    output = root / '.native/test-evidence/ios-sync' / uuid.uuid4().hex
    output.mkdir(parents=True, exist_ok=False)
    fixture = NativeSyncFixture(root, output)
    if artifact_manifest is not None:
        receipt = Path(artifact_manifest).read_bytes()
        (output / 'native-ios-sdk-artifacts.json').write_bytes(receipt)
        fixture.ledger.update(nativeArtifactManifest=str(artifact_manifest), nativeArtifactReceiptSha256=sha256(receipt))
    if (root / '.git').exists():
        fixture.ledger['consumerSourceRevision'] = subprocess.check_output(
            ['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip()
        fixture.ledger['consumerSourceStatus'] = subprocess.check_output(
            ['git', 'status', '--porcelain'], cwd=root, text=True)
    server = thread = None
    try:
        server = fixture.server()
        thread = threading.Thread(target=server.serve_forever, daemon=True)
        thread.start()
        endpoint = 'http://127.0.0.1:' + str(server.server_port)
        fixture.ledger.update(endpoint=endpoint)
        fixture.save()
        print('Native Sync loopback fixture evidence: ' + str(output), flush=True)
        yield [
            '--test_env=NUXIE_' + sdk.upper() + '_API_ENDPOINT=' + endpoint,
            '--test_env=NUXIE_NATIVE_SYNC_FIXTURE_ENDPOINT=' + endpoint,
        ]
        (output / 'verdict.json').write_text(json.dumps(fixture.verify(), indent=2) + '\n')
    finally:
        fixture.stop_event.set()
        if server is not None:
            if thread is not None and thread.is_alive():
                server.shutdown()
                thread.join(timeout=5)
            server.server_close()
        fixture.ledger.update(closedAt=time.time())
        fixture.save()
