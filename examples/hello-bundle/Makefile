CONTENTS = Hello.app/Contents

all:
	mkdir -p $(CONTENTS)/bin
	mkdir -p $(CONTENTS)/resources
	cc -c -o hello.o hello.c
	cc -o $(CONTENTS)/bin/hello hello.o
	cp manifest.json $(CONTENTS)/manifest.json
	cp greeting.txt $(CONTENTS)/resources/greeting.txt
	srvapp inspect ./Hello.app

check: all
	srvapp run ./Hello.app -- --check

open: all
	srvapp open ./Hello.app
