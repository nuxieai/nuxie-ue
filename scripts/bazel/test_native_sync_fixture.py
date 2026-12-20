import gzip
import hashlib
import json
from pathlib import Path
import tempfile
import threading
import unittest
from urllib.error import HTTPError
from urllib.request import Request, urlopen

from native_sync_fixture import NativeSyncFixture

ROOT = Path(__file__).resolve().parents[2]
GOLDEN = Path(__file__).resolve().parent / 'fixtures/native-batch-item-encoding.json'


class NativeSyncFixtureTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.output = Path(self.temporary.name)
        self.fixture = NativeSyncFixture(ROOT, self.output)
        self.server = self.fixture.server()
        self.thread = threading.Thread(target=self.server.serve_forever, daemon=True)
        self.thread.start()
        self.addCleanup(self.close_server)
        self.endpoint = 'http://127.0.0.1:' + str(self.server.server_port)
        self.key = 'pk_test_unreal_sync_unit'
        self.customer = 'unreal-sync-unit'
        self.post('/sync-test/register', {'apiKey': self.key, 'customerId': self.customer})

    def close_server(self):
        self.fixture.stop_event.set()
        self.server.shutdown()
        self.server.server_close()
        self.thread.join(timeout=5)

    def post(self, path, body, compressed=False):
        raw = json.dumps(body).encode()
        headers = {'Content-Type': 'application/json'}
        if compressed:
            raw = gzip.compress(raw)
            headers['Content-Encoding'] = 'gzip'
        return urlopen(Request(self.endpoint + path, raw, headers), timeout=3)

    def test_sync_spend_idempotent_replay_denial_events_and_verify(self):
        provenance = json.loads(GOLDEN.with_name('native-batch-item-provenance.json').read_text())
        self.assertEqual(hashlib.sha256(GOLDEN.read_bytes()).hexdigest(), provenance['sha256'])
        self.assertEqual(provenance['revision'], self.fixture.ledger['nativePins']['ios']['revision'])

        install_1 = '00000000-0000-4000-8000-000000000001'
        with self.post('/v1/sync', {'key': self.key, 'install': install_1,
                                    'person': {'id': '$anon_start'},
                                    'items': [{'n': 1, 'kind': 'identify', 'id': self.customer},
                                              {'n': 2, 'kind': 'set', 'set': {'tier': 'beta'}}]}) as response:
            synced = json.load(response)
            self.assertEqual(synced['id'], self.customer)
            self.assertEqual(synced['taken'], 2)
            self.assertEqual(synced['facts']['access']['credits']['balance'], 20)

        with self.post('/v1/sync', {'key': self.key, 'install': install_1,
                                    'person': {'id': '$anon_start'}, 'items': []}) as response:
            refreshed = json.load(response)
            self.assertEqual(refreshed['id'], self.customer)
            self.assertEqual(refreshed['taken'], 2)

        install_2 = '00000000-0000-4000-8000-000000000002'
        with self.post('/v1/sync', {'key': self.key, 'install': install_2,
                                    'person': {'id': '$anon_reset'}, 'items': []}) as response:
            reset_sync = json.load(response)
            self.assertEqual(reset_sync['id'], '$anon_reset')
            self.assertEqual(reset_sync['taken'], 0)

        with self.post('/v1/spend', {'key': self.key, 'install': '00000000-0000-4000-8000-000000000001',
                                     'feature': 'credits', 'amount': 4, 'operation': 'op-1'}) as response:
            first = json.load(response)
            self.assertTrue(first['spent'])
            self.assertEqual(first['balance'], 16)

        with self.post('/v1/spend', {'key': self.key, 'install': '00000000-0000-4000-8000-000000000001',
                                     'feature': 'credits', 'amount': 4, 'operation': 'op-1'}) as response:
            replay = json.load(response)
            self.assertTrue(replay['spent'])
            self.assertEqual(replay['balance'], 16)

        with self.post('/v1/spend', {'key': self.key, 'install': '00000000-0000-4000-8000-000000000001',
                                     'feature': 'credits', 'amount': 999, 'operation': 'op-deny'}) as response:
            denied = json.load(response)
            self.assertFalse(denied['spent'])
            self.assertEqual(denied['reason'], 'not_enough')
            self.assertEqual(denied['balance'], 16)

        with self.post('/v1/events', {'key': self.key, 'install': '00000000-0000-4000-8000-000000000001',
                                      'events': [{'id': 'evt-1', 'event': 'unreal_sync_probe', 'distinct_id': self.customer,
                                                  'at': '2026-12-16T00:00:00.000000Z', 'properties': {}}]},
                       compressed=True) as response:
            self.assertEqual(json.load(response)['accepted'], 1)

        with self.post('/sync-test/finish', {'apiKey': self.key, 'teardownCompleted': True,
                                             'observation': {'nativeVersion': '0.13.0'}, 'failure': None}) as response:
            self.assertEqual(json.load(response)['status'], 'retained')

        verdicts = self.fixture.verify()
        self.assertEqual(len(verdicts), 1)
        self.assertEqual(verdicts[0]['finalBalance'], 16)

    def test_uncompressed_events_and_wrong_api_key_are_rejected(self):
        with self.assertRaises(HTTPError) as error:
            self.post('/v1/events', {'key': self.key, 'events': [{'id': '1', 'event': 'x', 'distinct_id': self.customer}]})
        error.exception.close()
        with self.assertRaises(HTTPError) as error:
            self.post('/v1/sync', {'key': 'pk_test_wrong', 'person': {'id': self.customer}})
        error.exception.close()
        self.assertEqual(len(self.fixture.ledger['violations']), 2)


if __name__ == '__main__':
    unittest.main()
