<?php
declare(strict_types=1);

function hide_status_load_config(): array
{
    $path = __DIR__ . '/config.php';
    if (!is_file($path)) {
        http_response_code(500);
        header('Content-Type: application/json');
        echo json_encode(['ok' => false, 'error' => 'config.php missing']);
        exit;
    }
    /** @var array $cfg */
    $cfg = require $path;
    return $cfg;
}

function hide_status_json_response(array $payload, int $code = 200): void
{
    http_response_code($code);
    header('Content-Type: application/json');
    echo json_encode($payload, JSON_UNESCAPED_SLASHES);
    exit;
}

function hide_status_normalize_udid(string $udid): string
{
    return strtolower(trim($udid));
}

function hide_status_record_path(array $cfg, string $udid, string $brand): string
{
    $key = hash('sha256', hide_status_normalize_udid($udid) . '|' . strtolower($brand));
    $dir = $cfg['data_dir'];
    if (!is_dir($dir)) {
        mkdir($dir, 0750, true);
    }
    return $dir . '/' . $key . '.json';
}

function hide_status_read_record(array $cfg, string $udid, string $brand): ?array
{
    $path = hide_status_record_path($cfg, $udid, $brand);
    if (!is_file($path)) {
        return null;
    }
    $raw = file_get_contents($path);
    if ($raw === false) {
        return null;
    }
    $data = json_decode($raw, true);
    if (!is_array($data)) {
        return null;
    }
    $ttl = (int) ($cfg['ttl_seconds'] ?? 86400);
    $at = (int) ($data['hide_success_at'] ?? 0);
    if ($at > 0 && (time() - $at) > $ttl) {
        @unlink($path);
        return null;
    }
    return $data;
}

function hide_status_write_record(array $cfg, string $udid, string $brand, int $timestamp): array
{
    $path = hide_status_record_path($cfg, $udid, $brand);
    $record = [
        'udid' => hide_status_normalize_udid($udid),
        'brand' => strtolower($brand),
        'hide_success_at' => $timestamp,
        'consumed' => false,
    ];
    file_put_contents($path, json_encode($record, JSON_UNESCAPED_SLASHES), LOCK_EX);
    return $record;
}

function hide_status_assert_brand(array $cfg, string $brand): void
{
    $allowed = $cfg['allowed_brands'] ?? $cfg['brands'] ?? [];
    if (!in_array(strtolower($brand), $allowed, true)) {
        hide_status_json_response(['ok' => false, 'error' => 'invalid brand'], 400);
    }
}