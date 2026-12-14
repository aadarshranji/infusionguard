Stub headers used ONLY by `make qnx-syntax` on a Linux machine without the QNX SDP.
They declare just the QNX names InfusionGuard uses, written from the QNX 8.0
documentation. They are approximations: struct layouts and macro bodies are NOT
the real ones. Passing qnx-syntax means "the code is consistent with these
declarations", not "the code compiles with qcc". The real check is `make qnx`
or `make qnx-native` on QNX 8.0.
