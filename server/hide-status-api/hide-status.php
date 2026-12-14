<?php
declare(strict_types=1);

require __DIR__ . '/lib.php';

if ($_SERVER['REQUEST_METHOD'] !== 'GET') {
    hide_status_json_response(['ok' => false, 'error' => 'GET required'], 405);
}

$cfg = hide_status_load_config();
$readKey = $_SERVER['HTTP_X_HIDE_STATUS_KEY'] ?? '';
if (!hash_equals((string) $cfg['read_api_key'], $readKey)) {
    hide_status_json_response(['ok' => false, 'error' => 'unauthorized'], 401);
}

$udid = hide_status_normalize_udid((string) ($_GET['udid'] ?? ''));
$brand = strtolower((string) ($_GET['brand'] ?? ''));
if ($udid === '' || $brand === '') {
    hide_status_json_response(['ok' => false, 'error' => 'udid and brand required'], 400);
}
hide_status_assert_brand($cfg, $brand);

$record = hide_status_read_record($cfg, $udid, $brand);
$ready = is_array($record) && empty($record['consumed']);

$payload = [
    'ok' => true,
    'ready' => $ready,
    'udid' => $udid,
    'brand' => $brand,
];
if ($ready) {
    $payload['hide_success_at'] = (int) $record['hide_success_at'];
}

hide_status_json_response($payload);