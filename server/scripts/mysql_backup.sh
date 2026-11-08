#!/usr/bin/env bash
# Create a consistent MySQL backup from the running container.
set -euo pipefail

CONTAINER=${MYSQL_CONTAINER:-iot-mysql}
BACKUP_DIR=${MYSQL_BACKUP_DIR:-/var/backups/iot-home/mysql}
RETENTION_DAYS=${MYSQL_BACKUP_RETENTION_DAYS:-7}

umask 077
mkdir -p "$BACKUP_DIR"

stamp=$(date '+%Y%m%d-%H%M%S')
backup_file="$BACKUP_DIR/iot-home-$stamp.sql.gz"
temp_file="$backup_file.tmp"

cleanup() {
    rm -f "$temp_file"
}
trap cleanup EXIT

docker exec "$CONTAINER" sh -c '
    set -eu
    db=${MYSQL_DATABASE:?MYSQL_DATABASE is not set}
    user=${MYSQL_USER:?MYSQL_USER is not set}
    export MYSQL_PWD="$MYSQL_PASSWORD"
    exec mysqldump -u"$user" \
        --single-transaction \
        --quick \
        --routines \
        --events \
        --no-tablespaces \
        --databases "$db"
' | gzip -6 > "$temp_file"

gzip -t "$temp_file"
mv "$temp_file" "$backup_file"
trap - EXIT

find "$BACKUP_DIR" -type f -name 'iot-home-*.sql.gz' -mtime "+$RETENTION_DAYS" -delete

size_bytes=$(stat -c '%s' "$backup_file")
sha256=$(sha256sum "$backup_file" | awk '{print $1}')
printf 'backup=%s size_bytes=%s sha256=%s\n' "$backup_file" "$size_bytes" "$sha256"
