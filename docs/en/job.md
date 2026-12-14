# job — Job system

The job system (a thin wrapper over enkiTS). enkiTS headers are not exposed.

- Create one `job::scheduler` (`scheduler_desc`) and use `parallel_for()` to split ranges across workers. While waiting, the waiting thread helps with the work.
- In applications (`app::run()`), the game thread and render thread are registered as external threads (`register_external_thread()`). Therefore `parallel_for()` can be called from either thread (set `scheduler_desc::external_threads` to 2 or more).
- Asset loading (`asset::asset_loader`) also reads files on these workers.

## Headers

- [`ne/job/job.h`](#ne-job-job-h) — Job system (enkiTS)

<a id="ne-job-job-h"></a>

## `ne/job/job.h`

Job system (a thin wrapper over enkiTS). enkiTS headers are not exposed here so it can be replaced.

Thread numbers: 0 is the thread that created the scheduler (the main thread), 1.. are workers, and external threads follow. Each task receives the number of the thread running it, so it can be used to index per-thread buffers.

External threads: dedicated threads such as the game and render threads. After register_external_thread(), they can also call parallel_for() and wait(), and help with work while waiting.

### `ne::job::range`(struct)

```cpp
struct range
```

Range to process [begin, end)

- `u32 begin = 0` — Start of the range (inclusive)
- `u32 end = 0` — End of the range (exclusive)

### `ne::job::scheduler_desc`(struct)

```cpp
struct scheduler_desc
```

Settings for creating the job system (number of workers and external thread slots)

- `u32 worker_threads = 0` — Number of worker threads (0 means "logical core count - 1")
- `u32 external_threads = 0` — Number of dedicated threads that can be registered with register_external_thread()

### `ne::job::task`(class)

```cpp
class task : non_copyable
```

Work run asynchronously. Derive and implement execute(). The object must not be destroyed or resubmitted between submit() and done() (checked in the destructor).

- `explicit task( u32 batch_size = 1, u32 min_range = 1 ) noexcept` — Runs execute() in parallel over set_size elements, split into chunks of at least min_range (runs once by default)
- `bool done() const noexcept` — execute() has finished
- `void set_size( u32 batch_size, u32 min_range = 1 ) noexcept` — Changes the number of elements processed by the next submit() (not while running)

### `ne::job::scheduler`(class)

```cpp
class scheduler : non_copyable
```

Job system (wraps the enkiTS scheduler). Create one per process

- `static result<std::unique_ptr<scheduler>> create( const scheduler_desc& desc = {} )` — Creates the job system. Fails if threads cannot be created
- `~scheduler()` — Waits for running work to finish, then stops the workers
- `u32 thread_count() const noexcept` — Number of threads taking part in the work (the workers plus the main thread and external threads)
- `bool register_external_thread()` — Registers the calling thread as an external thread (false if no slot is free). Unregister before exiting
- `void unregister_external_thread()` — Unregisters the calling thread registered with register_external_thread()
- `void parallel_for( u32 count, u32 min_range, function_ref<void( range, u32 thread_index )> function )` — Processes [0, count) in parallel in chunks of at least min_range and waits until all are done. The calling thread helps while waiting. Write function to be thread-safe
- `void submit( task& work )` — Submits a task (a worker calls execute(); wait for it with wait() or done())
- `void wait( const task& work )` — Waits until work finishes (helps with other work while waiting)
