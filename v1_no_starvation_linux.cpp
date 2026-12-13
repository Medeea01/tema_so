#include <iostream>
#include <fstream>
#include <vector>
#include <deque>
#include <pthread.h>
#include <semaphore.h>
#include <unistd.h>
#include <time.h>

using namespace std;

const int W = 4;
const int DIR_NONE = -1;
const int DIR_N = 0;
const int DIR_S = 1;

struct Car {
    int id;
    int dir;
    int weight;
    int arrival_ms;
    int cross_ms;
    sem_t sem;
};

sem_t mutex_sem;
int bridge_dir = DIR_NONE;
int bridge_weight = 0;
int bridge_count = 0;
deque<Car*> wait_q;

struct timespec start_ts;
ofstream log_file;

long long get_time_us() {
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    return (now.tv_sec - start_ts.tv_sec) * 1000000LL +
           (now.tv_nsec - start_ts.tv_nsec) / 1000LL;
}

void write_log(const Car* c, const char* ev) {
    log_file << get_time_us() << " " << c->id << " "
             << (c->dir == DIR_N ? "N" : "S") << " "
             << c->weight << " NORM " << ev << " "
             << bridge_weight << "\n";
    log_file.flush();
}

Car* create_car(int id, int dir, int w, int arrival, int dur) {
    Car* c = new Car();
    c->id = id;
    c->dir = dir;
    c->weight = w;
    c->arrival_ms = arrival;
    c->cross_ms = dur;
    sem_init(&c->sem, 0, 0);
    return c;
}

bool can_enter(const Car* c) {
    if (bridge_count == 0) return c->weight <= W;
    return (bridge_dir == c->dir && bridge_weight + c->weight <= W);
}

void enter_bridge(Car* c) {
    bridge_dir = c->dir;
    bridge_weight += c->weight;
    bridge_count++;
    write_log(c, "ENTER");
}

void wake_next() {
    for (auto it = wait_q.begin(); it != wait_q.end(); ++it) {
        if (can_enter(*it)) {
            Car* next = *it;
            wait_q.erase(it);
            sem_post(&next->sem);
            return;
        }
    }
    sem_post(&mutex_sem);
}

void* car_thread(void* arg) {
    Car* c = (Car*)arg;
    if (c->arrival_ms > 0) usleep(c->arrival_ms * 1000);

    sem_wait(&mutex_sem);
    write_log(c, "REQ");

    if (can_enter(c)) {
        enter_bridge(c);
        sem_post(&mutex_sem);
    } else {
        wait_q.push_back(c);
        sem_post(&mutex_sem);

        sem_wait(&c->sem);
        enter_bridge(c);
        wake_next();
    }

    usleep(c->cross_ms * 1000);

    sem_wait(&mutex_sem);
    bridge_weight -= c->weight;
    bridge_count--;
    if (bridge_count == 0) bridge_dir = DIR_NONE;
    write_log(c, "EXIT");
    wake_next();

    return NULL;
}

void run_scenario(int type) {
    vector<Car*> cars;
    string filename;

    if (type == 1) {
        filename = "log_v1_opposite.txt";
        cars.push_back(create_car(1, DIR_N, 2, 0, 80));
        cars.push_back(create_car(2, DIR_S, 1, 15, 50));
        for (int i = 0; i < 10; i++) {
            cars.push_back(create_car(3 + i, DIR_N, 1, 25 + i * 35, 80));
        }
    } else {
        filename = "log_v1_heavy.txt";
        cars.push_back(create_car(1, DIR_N, 2, 0, 120));
        cars.push_back(create_car(2, DIR_N, 3, 15, 50));
        for (int i = 0; i < 8; i++) {
            cars.push_back(create_car(3 + i, DIR_N, 2, 30 + i * 50, 110));
        }
    }

    log_file.open(filename);
    bridge_dir = DIR_NONE;
    bridge_weight = 0;
    bridge_count = 0;
    wait_q.clear();
    sem_init(&mutex_sem, 0, 1);
    clock_gettime(CLOCK_MONOTONIC, &start_ts);

    vector<pthread_t> threads(cars.size());
    for (size_t i = 0; i < cars.size(); i++) {
        pthread_create(&threads[i], NULL, car_thread, cars[i]);
    }
    for (size_t i = 0; i < cars.size(); i++) {
        pthread_join(threads[i], NULL);
        sem_destroy(&cars[i]->sem);
        delete cars[i];
    }

    sem_destroy(&mutex_sem);
    log_file.close();
}

int main() {
    run_scenario(1);
    run_scenario(2);
    cout << "Done! Generated log_v1_opposite.txt and log_v1_heavy.txt" << endl;
    return 0;
}
