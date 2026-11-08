#!/usr/bin/env bash
# Read-only Aliyun ECS resource check. This script never restarts, removes,
# prunes, writes product configuration, or reads/prints secrets.
set -u

WARN_DISK_PERCENT=${WARN_DISK_PERCENT:-80}
CRIT_DISK_PERCENT=${CRIT_DISK_PERCENT:-90}
WARN_MEM_AVAIL_MB=${WARN_MEM_AVAIL_MB:-250}
CRIT_MEM_AVAIL_MB=${CRIT_MEM_AVAIL_MB:-150}
COMMAND_TIMEOUT_SECONDS=${COMMAND_TIMEOUT_SECONDS:-20}
MYSQL_QUERY_TIMEOUT_SECONDS=${MYSQL_QUERY_TIMEOUT_SECONDS:-30}

exit_code=0

section() {
    printf '\n===== %s =====\n' "$1"
}

note() {
    printf -- '- %s\n' "$1"
}

is_uint() {
    case "$1" in
        ''|*[!0-9]*) return 1 ;;
        *) return 0 ;;
    esac
}

set_exit_code() {
    if [ "$1" -gt "$exit_code" ]; then
        exit_code=$1
    fi
}

run_bounded() {
    local timeout_seconds=$1
    shift
    if command -v timeout >/dev/null 2>&1; then
        timeout -k 2s "$timeout_seconds" "$@"
    else
        "$@"
    fi
}

find_mysql_container() {
    local by_name
    by_name=$(run_bounded "$COMMAND_TIMEOUT_SECONDS" docker ps --filter 'name=iot-mysql' --format '{{.Names}}' 2>/dev/null | head -n 1)
    if [ -n "$by_name" ]; then
        printf '%s' "$by_name"
        return 0
    fi

    run_bounded "$COMMAND_TIMEOUT_SECONDS" docker ps --format '{{.Names}}\t{{.Image}}' 2>/dev/null \
        | awk -F '\t' '$2 ~ /^(docker\.io\/library\/)?mysql:/ { print $1; exit }'
}

# The container supplies credentials through its own environment. The value is
# consumed inside the container and is never printed or returned by this script.
mysql_query() {
    run_bounded "$MYSQL_QUERY_TIMEOUT_SECONDS" docker exec "$mysql_container" sh -c '
        if [ -n "${MYSQL_ROOT_PASSWORD:-}" ]; then
            MYSQL_PWD="$MYSQL_ROOT_PASSWORD" mysql -uroot --batch --raw --skip-column-names -e "$1"
        elif [ -n "${MYSQL_USER:-}" ] && [ -n "${MYSQL_PASSWORD:-}" ]; then
            MYSQL_PWD="$MYSQL_PASSWORD" mysql -u"$MYSQL_USER" --batch --raw --skip-column-names -e "$1"
        else
            mysql -uroot --batch --raw --skip-column-names -e "$1"
        fi
    ' sh "$1"
}

mysql_status_metric() {
    mysql_query "SHOW GLOBAL STATUS LIKE '$1'" | awk 'NR == 1 { print $2 }'
}

for value_name in WARN_DISK_PERCENT CRIT_DISK_PERCENT WARN_MEM_AVAIL_MB CRIT_MEM_AVAIL_MB COMMAND_TIMEOUT_SECONDS MYSQL_QUERY_TIMEOUT_SECONDS; do
    eval "value=\${$value_name}"
    if ! is_uint "$value"; then
        printf 'ERROR: %s must be a non-negative integer\n' "$value_name" >&2
        exit 2
    fi
done

if [ "$WARN_DISK_PERCENT" -ge "$CRIT_DISK_PERCENT" ]; then
    echo "ERROR: WARN_DISK_PERCENT must be below CRIT_DISK_PERCENT" >&2
    exit 2
fi
if [ "$CRIT_MEM_AVAIL_MB" -ge "$WARN_MEM_AVAIL_MB" ]; then
    echo "ERROR: CRIT_MEM_AVAIL_MB must be below WARN_MEM_AVAIL_MB" >&2
    exit 2
fi

section "Host"
date '+%Y-%m-%d %H:%M:%S %Z'
uptime || true
[ -r /etc/os-release ] && grep -E '^(PRETTY_NAME)=' /etc/os-release || true

section "Memory"
free -m || true
mem_available_kb=$(awk '/^MemAvailable:/ { print $2 }' /proc/meminfo)
if [ -n "${mem_available_kb:-}" ]; then
    mem_available_mb=$((mem_available_kb / 1024))
    note "MemAvailable: ${mem_available_mb} MB"
    if [ "$mem_available_mb" -lt "$CRIT_MEM_AVAIL_MB" ]; then
        note "CRITICAL: available memory is below ${CRIT_MEM_AVAIL_MB} MB"
        set_exit_code 2
    elif [ "$mem_available_mb" -lt "$WARN_MEM_AVAIL_MB" ]; then
        note "WARNING: available memory is below ${WARN_MEM_AVAIL_MB} MB"
        set_exit_code 1
    fi
else
    note "WARNING: unable to read MemAvailable"
    set_exit_code 1
fi

section "Disk"
disk_output=$(run_bounded "$COMMAND_TIMEOUT_SECONDS" df -h -x tmpfs -x devtmpfs -x squashfs) || true
printf '%s\n' "$disk_output"
while IFS= read -r line; do
    filesystem=$(printf '%s' "$line" | awk '{print $1}')
    usage=$(printf '%s' "$line" | awk '{print $5}' | tr -d '%')
    mountpoint=$(printf '%s' "$line" | awk '{print $6}')
    is_uint "$usage" || continue
    if [ "$usage" -ge "$CRIT_DISK_PERCENT" ]; then
        note "CRITICAL: ${filesystem} on ${mountpoint} is ${usage}% used"
        set_exit_code 2
    elif [ "$usage" -ge "$WARN_DISK_PERCENT" ]; then
        note "WARNING: ${filesystem} on ${mountpoint} is ${usage}% used"
        set_exit_code 1
    fi
done <<< "$disk_output"

section "Load and CPU"
nproc || true
cat /proc/loadavg || true

section "Block device I/O (5 x 1s)"
if command -v iostat >/dev/null 2>&1; then
    run_bounded "$COMMAND_TIMEOUT_SECONDS" iostat -x 1 5 || true
else
    note "WARNING: iostat is not installed; block-device utilization is unavailable"
    set_exit_code 1
fi

if command -v docker >/dev/null 2>&1; then
    section "Docker containers"
    ps_status=0
    ps_output=$(run_bounded "$COMMAND_TIMEOUT_SECONDS" docker ps -q 2>&1) || ps_status=$?

    if [ "$ps_status" -ne 0 ]; then
        note "WARNING: unable to query Docker containers; container state is unknown"
        note "$ps_output"
        set_exit_code 1
    elif [ -z "$ps_output" ]; then
        note "No running Docker containers"
    else
        run_bounded "$COMMAND_TIMEOUT_SECONDS" docker ps --format 'table {{.Names}}\t{{.Status}}\t{{.Image}}\t{{.Ports}}' || true
        mapfile -t container_ids <<< "$ps_output"
        for cid in "${container_ids[@]}"; do
            [ -n "$cid" ] || continue
            run_bounded "$COMMAND_TIMEOUT_SECONDS" docker inspect --format='- {{.Name}} state={{.State.Status}} restarts={{.RestartCount}} health={{if .State.Health}}{{.State.Health.Status}}{{else}}none{{end}}' "$cid" || true
        done

        section "Docker live resource usage"
        run_bounded "$COMMAND_TIMEOUT_SECONDS" docker stats --no-stream --format 'table {{.Name}}\t{{.CPUPerc}}\t{{.MemUsage}}\t{{.MemPerc}}\t{{.BlockIO}}\t{{.PIDs}}' || true
    fi

    section "Docker disk usage"
    run_bounded "$COMMAND_TIMEOUT_SECONDS" docker system df || true

    section "Largest container JSON logs"
    if [ -r /var/lib/docker/containers ]; then
        log_status=0
        log_find_output=$(run_bounded "$COMMAND_TIMEOUT_SECONDS" find /var/lib/docker/containers -type f -name '*.log' -printf '%s\t%p\n' 2>&1) || log_status=$?
        log_list=$(printf '%s\n' "$log_find_output" | sort -nr | head -n 5)
        if [ "$log_status" -ne 0 ]; then
            note "WARNING: unable to enumerate container JSON logs"
            note "$log_list"
            set_exit_code 1
        elif [ -z "$log_list" ]; then
            note "No readable container JSON logs found"
        else
            while IFS=$'\t' read -r size path; do
                [ -n "$size" ] || continue
                awk -v size="$size" -v path="$path" 'BEGIN { printf "- %.1f MiB %s\n", size / 1024 / 1024, path }'
            done <<< "$log_list"
        fi
    else
        note "WARNING: no read access to /var/lib/docker/containers; run as root/sudo or grant access"
        set_exit_code 1
    fi

    section "MySQL diagnostics"
    mysql_container=$(find_mysql_container)
    if [ -z "$mysql_container" ]; then
        note "WARNING: no running MySQL container found"
        set_exit_code 1
    elif ! mysql_query 'SELECT 1' >/dev/null 2>&1; then
        note "WARNING: MySQL container '$mysql_container' is running but cannot be queried"
        set_exit_code 1
    else
        note "Container: $mysql_container"

        note "Database sizes (MiB, approximate rows)"
        mysql_query "
            SELECT table_schema,
                   ROUND(SUM(data_length + index_length) / 1024 / 1024, 2),
                   SUM(table_rows)
            FROM information_schema.tables
            WHERE table_schema NOT IN ('information_schema', 'performance_schema', 'mysql', 'sys')
            GROUP BY table_schema
            ORDER BY SUM(data_length + index_length) DESC;" || true

        note "Largest tables (schema, table, total MiB, approximate rows)"
        mysql_query "
            SELECT table_schema,
                   table_name,
                   ROUND((data_length + index_length) / 1024 / 1024, 2),
                   table_rows
            FROM information_schema.tables
            WHERE table_schema NOT IN ('information_schema', 'performance_schema', 'mysql', 'sys')
            ORDER BY data_length + index_length DESC
            LIMIT 15;" || true

        note "Connection, query, and slow-query related settings"
        mysql_query "
            SHOW VARIABLES
            WHERE Variable_name IN (
                'max_connections',
                'slow_query_log',
                'long_query_time',
                'log_output',
                'innodb_buffer_pool_size'
            );" || true

        note "Runtime status counters"
        mysql_query "
            SHOW GLOBAL STATUS
            WHERE Variable_name IN (
                'Uptime',
                'Threads_connected',
                'Threads_running',
                'Max_used_connections',
                'Slow_queries',
                'Questions',
                'Innodb_data_read',
                'Innodb_data_written',
                'Innodb_os_log_written',
                'Innodb_data_fsyncs',
                'Innodb_buffer_pool_reads',
                'Innodb_buffer_pool_read_requests'
            );" || true

        note "Top statement digests by cumulative time"
        mysql_query "
            SELECT schema_name,
                   LEFT(REPLACE(digest_text, '\n', ' '), 160),
                   count_star,
                   ROUND(sum_timer_wait / 1000000000000, 2),
                   ROUND(avg_timer_wait / 1000000000, 2),
                   sum_rows_examined
            FROM performance_schema.events_statements_summary_by_digest
            WHERE schema_name IS NOT NULL
            ORDER BY sum_timer_wait DESC
            LIMIT 10;" 2>/dev/null \
            || note "WARNING: performance_schema statement digests are unavailable"

        innodb_read_1=$(mysql_status_metric Innodb_data_read)
        innodb_write_1=$(mysql_status_metric Innodb_data_written)
        sleep 1
        innodb_read_2=$(mysql_status_metric Innodb_data_read)
        innodb_write_2=$(mysql_status_metric Innodb_data_written)
        innodb_rates=$(awk \
            -v read_1="$innodb_read_1" \
            -v read_2="$innodb_read_2" \
            -v write_1="$innodb_write_1" \
            -v write_2="$innodb_write_2" '
            BEGIN {
                if (read_1 !~ /^[0-9]+$/ || read_2 !~ /^[0-9]+$/ ||
                    write_1 !~ /^[0-9]+$/ || write_2 !~ /^[0-9]+$/) {
                    print "unavailable"
                } else if (read_2 < read_1 || write_2 < write_1) {
                    print "unavailable (counter reset)"
                } else {
                    printf "read %.2f MiB/s, written %.2f MiB/s", \
                        (read_2 - read_1) / 1024 / 1024, \
                        (write_2 - write_1) / 1024 / 1024
                }
            }')
        note "InnoDB traffic over 1 second: $innodb_rates"
    fi
else
    note "Docker command not found"
fi

section "Safety"
case "$exit_code" in
    0) note "PASS: no configured resource threshold was exceeded" ;;
    1) note "WARNING: review resource usage before maintenance" ;;
    2) note "CRITICAL: do not start additional resource-heavy work" ;;
esac
printf '\nCheck complete. Exit code: %s\n' "$exit_code"
exit "$exit_code"
