# (gdb) source ~/tiny-lsm/test/test_gdb.gdb
catch throw std::runtime_error

shell echo -n "" > /home/seriok/tiny-lsm/test/gdb_log.txt
handle SIGSEGV stop print nopass
set logging file /home/seriok/tiny-lsm/test/gdb_log.txt
set logging overwrite on 
set logging on
 set print object on


run --gtest_filter=BloomFilterTest.ComprehensiveTest
shell echo -n "############################## INFORMATION OF BREAKPOINTS #############################"
shell echo -n "\n"
info b
delete

bloom_filter.cpp:24

