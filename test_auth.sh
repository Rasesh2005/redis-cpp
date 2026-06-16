./build/redis --requirepass secret --port 6386 > redis.log 2>&1 &
REDPID=$!
sleep 2
echo "PING before AUTH:"
redis-cli -p 6386 PING 2>&1 || echo "FAILED"
echo "AUTH secret:"
redis-cli -p 6386 AUTH secret 2>&1 || echo "FAILED"
echo "PING after AUTH:"
redis-cli -p 6386 PING 2>&1 || echo "FAILED"
echo "ACL WHOAMI:"
redis-cli -p 6386 ACL WHOAMI 2>&1 || echo "FAILED"
echo "ACL GETUSER default:"
redis-cli -p 6386 -a secret ACL GETUSER default 2>&1 || echo "FAILED"
kill $REDPID
