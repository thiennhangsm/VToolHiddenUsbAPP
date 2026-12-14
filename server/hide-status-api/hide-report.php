<?php
declare(strict_types=1);

require __DIR__ . '/lib.php';

if ($_SERVER['REQUEST_METHOD'] !== 'POST') {
    hide_status_json_response(['ok' => false, 'error' => 'POST required'], 405);
}

$cfg = hide_status_load_config();
$body = json_decode(file_get_contents('php://input') ?: '', true);
if (!is_array($body)) {
    hide_status_json_response(['ok' => false, 'error' => 'invalid JSON'], 400);
}

$apiKey = (string) ($body['api_key'] ?? '');
if (!hash_equals((string) $cfg['write_api_key'], $apiKey)) {
    hide_status_json_response(['ok' => false, 'error' => 'unauthorized'], 401);
}

$event = (string) ($body['event'] ?? '');
if ($event !== 'restore_prep_ready' && $event !== 'hide_success') {
    hide_status_json_response(['ok' => false, 'error' => 'invalid event'], 400);
}

$brand = strtolower((string) ($body['brand'] ?? ''));
$udid = hide_status_normalize_udid((string) ($body['udid'] ?? ''));
if ($udid === '' || strlen($udid) < 8) {
    hide_status_json_response(['ok' => false, 'error' => 'invalid udid'], 400);
}

hide_status_assert_brand($cfg, $brand);

$ts = time();
$record = hide_status_write_record($cfg, $udid, $brand, $ts);

hide_status_json_response([
    'ok' => true,
    'udid' => $record['udid'],
    'brand' => $record['brand'],
    'hide_success_at' => $record['hide_success_at'],
]);