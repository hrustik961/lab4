#include <iostream>
#include <fstream>
#include <sstream>
#include <vector>
#include <string>
#include <mutex> 
#include <thread>
#include <chrono>
#include <random>
#include <algorithm>
#include <iomanip>
#include <map>      
#include <numeric>  

#define M_FIELDS 2
#define TOTAL_OPERATIONS 100000 

using namespace std;

std::mutex cout_mutex;

class MultiFieldData {
private:
    int field_0;
    int field_1;

    std::mutex mutex_f0;
    std::mutex mutex_f1;

public:
    MultiFieldData() : field_0(0), field_1(0) {}

    void set_field(int field_index, int value) {
        if (field_index == 0) {
            std::lock_guard<std::mutex> lock(mutex_f0);
            field_0 = value;
        }
        else if (field_index == 1) {
            std::lock_guard<std::mutex> lock(mutex_f1);
            field_1 = value;
        }
    }

    int get_field(int field_index) {
        if (field_index == 0) {
            std::lock_guard<std::mutex> lock(mutex_f0);
            return field_0;
        }
        else if (field_index == 1) {
            std::lock_guard<std::mutex> lock(mutex_f1);
            return field_1;
        }
        return 0;
    }

    operator std::string() const {
        std::unique_lock<std::mutex> lock0(const_cast<std::mutex&>(mutex_f0), std::defer_lock);
        std::unique_lock<std::mutex> lock1(const_cast<std::mutex&>(mutex_f1), std::defer_lock);

        std::lock(lock0, lock1);

        return "F0=" + std::to_string(field_0) + ", F1=" + std::to_string(field_1);
    }
};

void generate_workload_file(const string& filename, const vector<int>& freqs) {
    if (freqs.size() != 5 || accumulate(freqs.begin(), freqs.end(), 0) != 100) {
        std::lock_guard<std::mutex> lock(cout_mutex);
        cerr << "incorrect frequencies fot " << filename << endl;
        return;
    }

    ofstream ofs(filename);
    if (!ofs.is_open()) {
        std::lock_guard<std::mutex> lock(cout_mutex);
        cerr << "can`t open file " << filename << endl;
        return;
    }

    vector<string> actions;
    for (int i = 0; i < freqs[0]; ++i) actions.push_back("read 0");
    for (int i = 0; i < freqs[1]; ++i) actions.push_back("write 0 1");
    for (int i = 0; i < freqs[2]; ++i) actions.push_back("read 1");
    for (int i = 0; i < freqs[3]; ++i) actions.push_back("write 1 1");
    for (int i = 0; i < freqs[4]; ++i) actions.push_back("string");

    std::random_device rd;
    std::mt19937 g(rd());

    for (size_t i = 0; i < TOTAL_OPERATIONS; ++i) {
        int action_index = g() % actions.size();
        ofs << actions[action_index] << "\n";
    }

    ofs.close();

    std::lock_guard<std::mutex> lock(cout_mutex);
    cout << "action file created: " << filename << " (" << TOTAL_OPERATIONS << " operations)" << endl;
}


void execute_actions(MultiFieldData& data, const string& filename, long long& total_duration) {
    ifstream ifs(filename);
    if (!ifs.is_open()) {
        std::lock_guard<std::mutex> lock(cout_mutex);
        cerr << "can`t open action file " << filename << endl;
        total_duration = 0;
        return;
    }

    string line;
    vector<string> actions;
    while (getline(ifs, line)) {
        if (!line.empty()) {
            actions.push_back(line);
        }
    }
    ifs.close();

    auto start = chrono::high_resolution_clock::now();

    for (const string& action : actions) {
        stringstream ss(action);
        string command;
        ss >> command;

        if (command == "write") {
            int index, value;
            ss >> index >> value;
            data.set_field(index, value);
        }
        else if (command == "read") {
            int index;
            ss >> index;
            data.get_field(index);
        }
        else if (command == "string") {
            (std::string)data;
        }
    }

    auto end = chrono::high_resolution_clock::now();
    total_duration = chrono::duration_cast<chrono::microseconds>(end - start).count();
}

long long run_test(MultiFieldData& data, const string& base_filename, int num_threads) {
    vector<thread> threads;
    vector<long long> durations(num_threads, 0);

    for (int i = 0; i < num_threads; ++i) {
        string filename = base_filename + "_" + to_string(i) + ".txt";
        threads.emplace_back(execute_actions, ref(data), filename, ref(durations[i]));
    }

    for (auto& t : threads) {
        if (t.joinable()) {
            t.join();
        }
    }

    long long max_duration = 0;
    for (long long d : durations) {
        if (d > max_duration) max_duration = d;
    }

    return max_duration;
}


int main() {

    std::lock_guard<std::mutex> main_lock(cout_mutex);
    cout << "lab 4 variant 2" << endl;

    const vector<int> freq_a = { 40, 5, 5, 5, 45 };
    const vector<int> freq_b = { 20, 20, 20, 20, 20 };
    const vector<int> freq_c = { 1, 47, 1, 1, 50 };

    cout << "\n1. creating atcion file" << endl;

    main_lock.~lock_guard();
    try {
        for (int i = 0; i < 3; ++i) {
            generate_workload_file("workload_a_" + to_string(i) + ".txt", freq_a);
            generate_workload_file("workload_b_" + to_string(i) + ".txt", freq_b);
            generate_workload_file("workload_c_" + to_string(i) + ".txt", freq_c);
        }
    }
    catch (const std::exception& e) {
        cerr << "error during file generation: " << e.what() << endl;
        return 1;
    }
    new (&main_lock) std::lock_guard<std::mutex>(cout_mutex);


    cout << "\n2.performing multithreaded tests (mcs)" << endl;
    MultiFieldData data;

    map<string, map<int, long long>> results;
    vector<pair<string, string>> tests = { {"a", "workload_a"}, {"b", "workload_b"}, {"c", "workload_c"} };


    for (const auto& test : tests) {
        cout << "\n Test " << test.first << " (" << test.second << ") " << endl;

        for (int threads = 1; threads <= 3; ++threads) {
            long long duration;
            try {
                if (threads > 1) {
                    duration = run_test(data, test.second, threads);
                }
                else {
                    execute_actions(data, test.second + "_0.txt", duration);
                }
                results[test.first][threads] = duration;

                cout << "time (" << threads << " threads): " << duration << " mcs" << endl;

            }
            catch (const std::system_error& e) {
                cerr << "error while making threads (" << threads << "): " << e.what() << endl;
                results[test.first][threads] = 0;
            }
            catch (const std::exception& e) {
                cerr << "error while test (" << threads << "): " << e.what() << endl;
                results[test.first][threads] = 0;
            }
        }
    }


    cout << "RESULTS:" << endl;
    cout << "| FILE | 1 thread ms  | 2 threads ms | 3 threads ms |" << endl;

    for (const auto& test : tests) {
        if (results[test.first].count(1)) {
            double time_1ms = (double)results[test.first].count(1) ? (double)results[test.first][1] / 1000.0 : 0.0;
            double time_2ms = (double)results[test.first].count(2) ? (double)results[test.first][2] / 1000.0 : 0.0;
            double time_3ms = (double)results[test.first].count(3) ? (double)results[test.first][3] / 1000.0 : 0.0;

            cout << "| " << test.first << " | "
                << fixed << setprecision(0) << time_1ms << " | "
                << fixed << setprecision(0) << time_2ms << " | "
                << fixed << setprecision(0) << time_3ms << " |" << endl;
        }
        else {
            cout << "| " << test.first << " | Failed | Failed | Failed |" << endl;
        }
    }

    return 0;
}