-- Alerts: sends a phone notification when the heart rate stays
-- below 60 or above 100. Run this once in the Supabase SQL Editor.

-- 1. Let the database send web requests
create extension if not exists pg_net;

-- 2. A small table that remembers every alert that was sent
create table if not exists public.alerts (
  id bigint generated always as identity primary key,
  message text not null,
  created_at timestamptz not null default now()
);
alter table public.alerts enable row level security;  -- locked: only the database itself uses it

-- 3. The check that runs after every new reading
create or replace function public.check_reading()
returns trigger
language plpgsql
security definer
set search_path = ''
as $$
declare
  -- ---- SETTINGS: change these three lines ----
  ntfy_topic constant text := 'Aranybrb';
  low_limit  constant int  := 60;    -- alert below this
  high_limit constant int  := 100;   -- alert above this
  -- --------------------------------------------
  recent int[];
  last_alert timestamptz;
  alert_text text;
begin
  -- Take the 3 newest readings from the last 30 seconds
  select array_agg(r.bpm) into recent
  from (
    select bpm from public.readings
    where created_at > now() - interval '30 seconds'
    order by created_at desc
    limit 3
  ) r;

  -- Fewer than 3 recent readings: not enough to judge
  if recent is null or array_length(recent, 1) < 3 then
    return new;
  end if;

  -- Alert only if all 3 are out of range, so one odd reading is ignored
  if recent[1] < low_limit and recent[2] < low_limit and recent[3] < low_limit then
    alert_text := 'Heart rate is low: ' || new.bpm || ' BPM (below ' || low_limit || ')';
  elsif recent[1] > high_limit and recent[2] > high_limit and recent[3] > high_limit then
    alert_text := 'Heart rate is high: ' || new.bpm || ' BPM (above ' || high_limit || ')';
  else
    return new;
  end if;

  -- At most one alert every 5 minutes, so the phone is not flooded
  select max(created_at) into last_alert from public.alerts;
  if last_alert is not null and last_alert > now() - interval '1 minutes' then
    return new;
  end if;

  -- Record the alert, then send it to the ntfy notification service
  insert into public.alerts (message) values (alert_text);
  perform net.http_post(
    url := 'https://ntfy.sh',
    body := jsonb_build_object(
      'topic', ntfy_topic,
      'title', 'Heart Monitor',
      'message', alert_text,
      'priority', 4,
      'tags', jsonb_build_array('warning')
    )
  );
  return new;

exception when others then
  -- If anything in the alert step fails, still save the reading
  return new;
end;
$$;

-- 4. Run the check after each new row in "readings"
drop trigger if exists readings_check on public.readings;
create trigger readings_check
  after insert on public.readings
  for each row execute function public.check_reading();
