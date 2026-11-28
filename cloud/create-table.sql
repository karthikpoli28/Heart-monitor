create table public.readings (
  id bigint generated always as identity primary key,
  bpm integer not null,
  created_at timestamptz not null default now()
);
alter table public.readings enable row level security;
grant select, insert on public.readings to anon;
create policy "anyone can read" on public.readings for select to anon using (true);
create policy "anyone can add" on public.readings for insert to anon with check (true);
