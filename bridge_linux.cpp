#include <iostream>
#include <fstream>
#include <vector>
#include <deque>
#include <pthread.h>
#include <semaphore.h>
#include <unistd.h>
#include <time.h>
#include <cstdlib>

using namespace std;

const int W = 4;
const int K = 3;
const int P = 1;

const int DIR_NONE = -1;
const int DIR_N = 0;
const int DIR_S = 1;

struct Car {
    int id;
    int dir;
    int weight;
    int arrival_ms;
    int cross_ms;
    long long req_order;
    int opp_count;
    int same_overtakes;
    sem_t sem;
};

sem_t mutex_sem;

int bridge_dir = DIR_NONE;
int last_dir = DIR_NONE;
int bridge_weight = 0;
int bridge_count = 0;
bool draining = false;
long long req_counter = 0;

deque<Car*> queue_n;
deque<Car*> queue_s;

struct timespec start_ts;
ofstream log_file;

deque<Car*>& get_queue(int dir) {
    return (dir == DIR_N) ? queue_n : queue_s;
}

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

bool check_g(int dir, long long order) {
    for (Car* w : get_queue(dir)) {
        if (w->req_order < order && w->same_overtakes >= P) {
            return false;
        }
    }
    return true;
}

bool check_f(int dir) {
    deque<Car*>& opp = get_queue(1 - dir);
    if (opp.empty()) return true;
    if (draining) return false;
    return opp.front()->opp_count < K;
}

bool can_enter(const Car* c) {
    int d = c->dir;
    deque<Car*>& opp = get_queue(1 - d);

    if (bridge_count > 0 && bridge_dir != d) return false;
    if (bridge_weight + c->weight > W) return false;
    if (!check_g(d, c->req_order)) return false;

    if (opp.empty()) return true;
    if (bridge_count > 0) return check_f(d);
    return false;
}

void enter_bridge(Car* c) {
    int d = c->dir;
    for (Car* w : get_queue(1 - d)) {
        w->opp_count++;
    }
    for (Car* w : get_queue(d)) {
        if (w->req_order < c->req_order) {
            w->same_overtakes++;
        }
    }

    bridge_dir = d;
    last_dir = d;
    bridge_weight += c->weight;
    bridge_count++;
    write_log(c, "ENTER");
}

int choose_dir() {
    if (queue_n.empty() && queue_s.empty()) return DIR_NONE;
    if (!queue_n.empty() && queue_s.empty()) return DIR_N;
    if (queue_n.empty() && !queue_s.empty()) return DIR_S;

    int op_n = queue_n.front()->opp_count;
    int op_s = queue_s.front()->opp_count;
    if (op_n > op_s) return DIR_N;
    if (op_s > op_n) return DIR_S;

    if (last_dir == DIR_N) return DIR_S;
    if (last_dir == DIR_S) return DIR_N;

    return (queue_n.front()->req_order < queue_s.front()->req_order) ? DIR_N : DIR_S;
}

void wake_next() {
    if (bridge_count == 0) {
        draining = false;
        int chosen = choose_dir();
        if (chosen != DIR_NONE) {
            deque<Car*>& q = get_queue(chosen);
            Car* next = q.front();
            q.pop_front();
            sem_post(&next->sem);
            return;
        }
    } else {
        int d = bridge_dir;
        if (check_f(d)) {
            deque<Car*>& q = get_queue(d);
            for (auto it = q.begin(); it != q.end(); ++it) {
                Car* cand = *it;
                if (bridge_weight + cand->weight <= W && check_g(d, cand->req_order)) {
                    q.erase(it);
                    sem_post(&cand->sem);
                    return;
                }
            }
        }
    }
    sem_post(&mutex_sem);
}

void* car_thread(void* arg) {
    Car* c = (Car*)arg;
    if (c->arrival_ms > 0) usleep(c->arrival_ms * 1000);

    sem_wait(&mutex_sem);
    c->req_order = ++req_counter;
    c->opp_count = 0;
    c->same_overtakes = 0;
    write_log(c, "REQ");

    if (can_enter(c)) {
        enter_bridge(c);
        sem_post(&mutex_sem);
    } else {
        get_queue(c->dir).push_back(c);
        wake_next();

        sem_wait(&c->sem);
        enter_bridge(c);
        wake_next();
    }

    usleep(c->cross_ms * 1000);

    sem_wait(&mutex_sem);
    bridge_weight -= c->weight;
    bridge_count--;
    if (bridge_count == 0) {
        bridge_dir = DIR_NONE;
        draining = false;
    } else if (!get_queue(1 - bridge_dir).empty()) {
        draining = true;
    }
    write_log(c, "EXIT");
    wake_next();

    return NULL;
}

int main() {
    const int NUM_CARS = 60;
    srand((unsigned int)time(NULL));

    log_file.open("log_bridge_linux.txt");
    sem_init(&mutex_sem, 0, 1);
    clock_gettime(CLOCK_MONOTONIC, &start_ts);

    vector<Car*> cars;
    int t = 0;
    for (int i = 1; i <= NUM_CARS; i++) {
        Car* c = new Car();
        c->id = i;
        c->dir = rand() % 2;
        c->weight = (rand() % 3) + 1;
        t += 5 + (rand() % 30);
        c->arrival_ms = t;
        c->cross_ms = 12 + (rand() % 22);
        sem_init(&c->sem, 0, 0);
        cars.push_back(c);
    }

    vector<pthread_t> threads(NUM_CARS);
    for (int i = 0; i < NUM_CARS; i++) {
        pthread_create(&threads[i], NULL, car_thread, cars[i]);
    }
    for (int i = 0; i < NUM_CARS; i++) {
        pthread_join(threads[i], NULL);
        sem_destroy(&cars[i]->sem);
        delete cars[i];
    }

    sem_destroy(&mutex_sem);
    log_file.close();
    cout << "Done! Log saved to log_bridge_linux.txt" << endl;
    return 0;
}
