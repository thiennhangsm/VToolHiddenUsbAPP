<?php
declare(strict_types=1);

return [
    // iOS IPA embeds write_api_key; Windows embeds read_api_key only.
    'write_api_key' => 'CHANGE_ME_WRITE_KEY_MATCH_IPA',
    'read_api_key' => 'CHANGE_ME_READ_KEY_FOR_WINDOWS',
    'ttl_seconds' => 86400,
    'data_dir' => __DIR__ . '/data',
    'allowed_brands' => ['kratius', 'i3u', 'ikeypro', 'iactivator'],
];