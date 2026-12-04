RBcreator: 
	g++ -g -I../include -L../bin/static RBcreator.cpp -o RBcreator -lRingBuf -lpthread

all:
	g++ -g -I../include -L../bin/static RBcreator.cpp -o RBcreator -lRingBuf -lpthread
	g++ -g -I../include -L../bin/static test.cpp -o test -lRingBuf -lpthread

test:
	g++ -g -I../include -L../bin/static test.cpp -o test -lRingBuf -lpthread

install:
	cp -p RBcreator ../bin

clean:
	rm -f test RBcreator