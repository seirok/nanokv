# source ~/tiny-lsm/test/test_gdb.gdb
# b engine.cpp:541 if (*iter).first.c_str()=="key2920"



set logging file /home/seriok/tiny-lsm/test/gdb_log.txt
set logging overwrite on 
set logging on
set $lcnt=0
b test_lsm.cpp:77 if i==2920
commands
    b engine.cpp:141 if sst_id==63
    commands
    end
    continue
end

run
delete


# ----------------------------------------------------------------
set logging file /home/seriok/tiny-lsm/test/gdb_log.txt
set logging overwrite on 
set logging on
set $lcnt=0
b sst_iterator.cpp:282
commands
    set $lcnt++
    p iter.key()
    p iter.value()
    p iter.m_sst->get_sst_id()
    continue
end

delete

b test_lsm.cpp:77 if i==2920
commands
    b engine.cpp:137
    commands
        b engine.cpp:143
        commands
            b engine.cpp:147
            commands

            end
            continue
        end
        continue
    end
    continue
end

delete