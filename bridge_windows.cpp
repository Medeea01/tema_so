#include <iostream>
#include <fstream>
#include <vector>
#include <deque>
#include <windows.h>
#include <cstdlib>
#include <ctime>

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
    HANDLE sem;
};

HANDLE mutex_sem;

int bridge_dir = DIR_NONE;
int last_dir = DIR_NONE;
int bridge_weight = 0;
int bridge_count = 0;
bool draining = false;
long long req_counter = 0;

deque<Car*> queue_n;
deque<Car*> queue_s;

LARGE_INTEGER qpc_freq;
LARGE_INTEGER qpc_start;
ofstream log_file;

deque<Car*>& get_queue(int dir) {
    return (dir == DIR_N) ? queue_n : queue_s;
}

long long get_time_us() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return ((now.QuadPart - qpc_start.QuadPart) * 1000000LL) / qpc_freq.QuadPart;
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
            ReleaseSemaphore(next->sem, 1, NULL);
            return;
        }
    }
    else {
        int d = bridge_dir;
        if (check_f(d)) {
            deque<Car*>& q = get_queue(d);
            for (auto it = q.begin(); it != q.end(); ++it) {
                Car* cand = *it;
                if (bridge_weight + cand->weight <= W && check_g(d, cand->req_order)) {
                    q.erase(it);
                    ReleaseSemaphore(cand->sem, 1, NULL);
                    return;
                }
            }
        }
    }
    ReleaseSemaphore(mutex_sem, 1, NULL);
}

DWORD WINAPI car_thread(LPVOID arg) {
    Car* c = (Car*)arg;
    if (c->arrival_ms > 0) Sleep(c->arrival_ms);

    WaitForSingleObject(mutex_sem, INFINITE);
    c->req_order = ++req_counter;
    c->opp_count = 0;
    c->same_overtakes = 0;
    write_log(c, "REQ");

    if (can_enter(c)) {
        enter_bridge(c);
        ReleaseSemaphore(mutex_sem, 1, NULL);
    }
    else {
        get_queue(c->dir).push_back(c);
        wake_next();

        WaitForSingleObject(c->sem, INFINITE);
        enter_bridge(c);
        wake_next();
    }

    Sleep(c->cross_ms);

    WaitForSingleObject(mutex_sem, INFINITE);
    bridge_weight -= c->weight;
    bridge_count--;
    if (bridge_count == 0) {
        bridge_dir = DIR_NONE;
        draining = false;
    }
    else if (!get_queue(1 - bridge_dir).empty()) {
        draining = true;
    }
    write_log(c, "EXIT");
    wake_next();

    return 0;
}

int main() {
    const int NUM_CARS = 60;
    srand((unsigned int)time(NULL));

    log_file.open("log_bridge_windows.txt");
    mutex_sem = CreateSemaphoreA(NULL, 1, 1, NULL);
    QueryPerformanceFrequency(&qpc_freq);
    QueryPerformanceCounter(&qpc_start);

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
        c->sem = CreateSemaphoreA(NULL, 0, 1, NULL);
        cars.push_back(c);
    }

    vector<HANDLE> threads(NUM_CARS);
    for (int i = 0; i < NUM_CARS; i++) {
        threads[i] = CreateThread(NULL, 0, car_thread, cars[i], 0, NULL);
    }

    for (int i = 0; i < NUM_CARS; i++) {
        WaitForSingleObject(threads[i], INFINITE);
        CloseHandle(threads[i]);
        CloseHandle(cars[i]->sem);
        delete cars[i];
    }

    CloseHandle(mutex_sem);
    log_file.close();
    cout << "Done! Log saved to log_bridge_windows.txt" << endl;
    return 0;
}