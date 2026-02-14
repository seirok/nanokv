# (gdb) source ~/tiny-lsm/test/test_gdb.gdb
catch throw
catch throw std::runtime_error

shell echo -n "" > /home/seriok/tiny-lsm/test/gdb_log.txt
handle SIGSEGV stop print nopass
set logging file /home/seriok/tiny-lsm/test/gdb_log.txt
set logging overwrite on 
set logging on
 set print object on

delete 

# run --gtest_filter=LSMTest.Persistence
run  --gtest_filter=TrancTest.LARGE_SCALE_READ_COMMITTED_CHECK
info b



