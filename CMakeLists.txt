cmake_minimum_required(VERSION 4.1)
project(LORECompressor)

set(CMAKE_CXX_STANDARD 20)

add_executable(LORECompressor main.cpp
        BWT/BWT.cpp
        BWT/BWT.h
        BE/BigEndian.cpp
        BE/BigEndian.h
        MTF/MTF.cpp
        MTF/MTF.h
        RLE/RLE.cpp
        RLE/RLE.h
        HuffmanEncoding/Huffman.cpp
        HuffmanEncoding/Huffman.h
        Compressor.cpp
        Compressor.h)
