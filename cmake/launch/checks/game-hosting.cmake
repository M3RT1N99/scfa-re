# The Go programs that host games. Their tests with a Redis run only where GitHub starts one.
scfa_check_needs(PROGRAMS go)
scfa_check_setup("go env GOVERSION")
scfa_check_run(cmake -E chdir tools go vet ./cmd/control-service/ ./cmd/server-host/ ./cmd/desync-diff/ ./opsig/)
scfa_check_run(cmake -E chdir tools go test -count=1 ./cmd/control-service/ ./cmd/server-host/ ./cmd/desync-diff/ ./opsig/)
scfa_check_only_on_github("the tests of the control service need a Redis server" "go test -count=1 ./cmd/control-service/")
