#!/usr/bin/env -S tcc -g -o nob -I. -run tools/run.c run
// This will :
//  * compile the current file (build system) with tcc and produce ./nob executable
//  * run the build system ( ./nob ) with tcc ( And the build system will use tcc, because build system was compiled with tcc )
//  * It will produce bin/brplot
//  * And it will run bin/brplot because ./nob was ran with 'run' command
//
// This means you can just run: ./tools/run.c
// and you should get a brplot window...
#include "nob.c"
