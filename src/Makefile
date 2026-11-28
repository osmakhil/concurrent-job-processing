CXX      ?= g++
CXXFLAGS ?= -std=gnu++17 -O2 -pthread -Wall -Wextra

concurrent_jobs: main.cpp Job.hpp BlockingQueue.hpp ThreadPool.hpp PriorityThreadPool.hpp Deadlock.hpp
	$(CXX) $(CXXFLAGS) main.cpp -o concurrent_jobs

run: concurrent_jobs
	./concurrent_jobs

clean:
	rm -f concurrent_jobs
